/*
 * raf_ble.c
 *
 *  RAF BLE - Non-Blocking Bluetooth Low Energy Service Implementation (Layer 3)
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#include "raf_ble.h"

#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "raf_hal_ble.h"
#include "raf_ringbuf.h"

static const char *TAG = "RAF_BLE";

#define BLE_DEFAULT_RB_BYTES  2048U
#define BLE_TX_ITEM_MAX       256U
#define BLE_RX_LINE_MAX       128U
#define BLE_TX_TASK_STACK     3072U

static bool              s_initialized = false;
static volatile bool     s_running = false;
static raf_rb_t          s_tx_rb = {0};
static SemaphoreHandle_t s_lock = NULL;
static TaskHandle_t      s_task = NULL;
static raf_ble_rx_cb_t   s_rx_cb = NULL;
static void             *s_rx_ctx = NULL;
static raf_ble_stats_t   s_stats;

static void on_hal_ble_rx(const uint8_t *data, size_t len, void *ctx)
{
    (void)ctx;
    if (data == NULL || len == 0U) {
        return;
    }

    char line[BLE_RX_LINE_MAX];
    size_t copy = (len < sizeof(line) - 1U) ? len : (sizeof(line) - 1U);
    memcpy(line, data, copy);
    line[copy] = '\0';

    while (copy > 0U && (line[copy - 1U] == '\r' ||
                         line[copy - 1U] == '\n' ||
                         line[copy - 1U] == '\0')) {
        line[--copy] = '\0';
    }

    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_stats.rx_packets++;
        xSemaphoreGive(s_lock);
    }

    if (copy > 0U && s_rx_cb != NULL) {
        s_rx_cb(line, s_rx_ctx);
    }
}

static void ble_tx_task(void *arg)
{
    (void)arg;

    while (s_running) {
        size_t sz = 0;
        char *item = (char *)raf_rb_receive(&s_tx_rb, &sz, 50);
        if (item == NULL) {
            continue;
        }

        if (raf_hal_ble_is_notify_enabled()) {
            const size_t slen = strlen(item);
            if (slen > 0U &&
                raf_hal_ble_notify((const uint8_t *)item, slen) == ESP_OK) {
                if (s_lock != NULL) {
                    xSemaphoreTake(s_lock, portMAX_DELAY);
                    s_stats.tx_sent++;
                    xSemaphoreGive(s_lock);
                }
            }
        }

        raf_rb_free(&s_tx_rb, item);
    }

    s_task = NULL;
    vTaskDelete(NULL);
}

esp_err_t raf_ble_init(const raf_ble_cfg_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    const size_t rb_bytes = (cfg->tx_ringbuf_bytes > 0U)
                                ? cfg->tx_ringbuf_bytes : BLE_DEFAULT_RB_BYTES;
    esp_err_t err = raf_rb_init(&s_tx_rb, rb_bytes);
    if (err != ESP_OK) {
        vSemaphoreDelete(s_lock);
        s_lock = NULL;
        return err;
    }

    err = raf_hal_ble_init(cfg->device_name, on_hal_ble_rx, NULL);
    if (err != ESP_OK) {
        raf_rb_deinit(&s_tx_rb);
        vSemaphoreDelete(s_lock);
        s_lock = NULL;
        return err;
    }

    memset(&s_stats, 0, sizeof(s_stats));
    s_initialized = true;
    ESP_LOGI(TAG, "init OK (name=%s, rb=%u B)",
             (cfg->device_name != NULL) ? cfg->device_name : "RAF-ESP32",
             (unsigned)rb_bytes);
    return ESP_OK;
}

esp_err_t raf_ble_start(void)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_running) {
        return ESP_OK;
    }

    s_running = true;
    if (xTaskCreate(ble_tx_task, "raf_ble_tx", BLE_TX_TASK_STACK, NULL,
                    3, &s_task) != pdPASS) {
        s_running = false;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t raf_ble_stop(void)
{
    if (!s_running) {
        return ESP_OK;
    }

    s_running = false;
    for (int i = 0; i < 20 && s_task != NULL; i++) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    return ESP_OK;
}

esp_err_t raf_ble_deinit(void)
{
    if (!s_initialized) {
        return ESP_OK;
    }

    (void)raf_ble_stop();
    (void)raf_hal_ble_deinit();
    raf_rb_deinit(&s_tx_rb);

    if (s_lock != NULL) {
        vSemaphoreDelete(s_lock);
        s_lock = NULL;
    }
    s_initialized = false;
    return ESP_OK;
}

esp_err_t raf_ble_set_rx_cb(raf_ble_rx_cb_t cb, void *ctx)
{
    s_rx_cb = cb;
    s_rx_ctx = ctx;
    return ESP_OK;
}

esp_err_t raf_ble_send(const char *str)
{
    if (!s_initialized || !s_running || !raf_rb_is_ready(&s_tx_rb)) {
        return ESP_ERR_INVALID_STATE;
    }
    if (str == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    if (!raf_hal_ble_is_notify_enabled()) {
        return ESP_OK;
    }

    const size_t len = strlen(str) + 1U;
    if (len > BLE_TX_ITEM_MAX) {
        return ESP_ERR_INVALID_SIZE;
    }

    if (!raf_rb_send(&s_tx_rb, str, len, 0)) {
        if (s_lock != NULL) {
            xSemaphoreTake(s_lock, portMAX_DELAY);
            s_stats.tx_dropped++;
            xSemaphoreGive(s_lock);
        }
        return ESP_ERR_NO_MEM;
    }

    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_stats.tx_queued++;
        xSemaphoreGive(s_lock);
    }
    return ESP_OK;
}

bool raf_ble_is_connected(void)
{
    return s_initialized && raf_hal_ble_is_connected();
}

bool raf_ble_is_healthy(void)
{
    return s_initialized && s_running;
}

raf_ble_stats_t raf_ble_get_stats(void)
{
    raf_ble_stats_t snap;
    memset(&snap, 0, sizeof(snap));
    if (!s_initialized || s_lock == NULL) {
        return snap;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    snap = s_stats;
    xSemaphoreGive(s_lock);

    snap.healthy = s_running;
    snap.connected = raf_hal_ble_is_connected();
    snap.notify_enabled = raf_hal_ble_is_notify_enabled();
    return snap;
}
