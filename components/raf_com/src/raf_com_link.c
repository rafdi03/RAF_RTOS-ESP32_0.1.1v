/*
 * raf_com_link.c
 *
 *  RAF Com - Modular Wired Link Router (UART <-> CAN Bus)
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#include "raf_com_link.h"

#include <string.h>
#include <strings.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "raf_com_can.h"
#include "raf_com_uart.h"
#include "raf_ringbuf.h"

static const char *TAG = "RAF_LINK";

#define LINK_TX_RINGBUF_BYTES  2048
#define LINK_TX_ITEM_MAX       256
#define LINK_TX_TASK_STACK     3072

static bool                 s_initialized = false;
static volatile bool        s_running = false;
static raf_com_link_type_t  s_active = RAF_LINK_UART;
static raf_rb_t             s_tx_rb = {0};
static TaskHandle_t         s_tx_task = NULL;
static SemaphoreHandle_t    s_lock = NULL;
static raf_com_link_rx_cb_t s_rx_cb = NULL;
static void                *s_rx_ctx = NULL;
static raf_com_link_stats_t s_stats;

static bool is_link_healthy(raf_com_link_type_t link)
{
    return (link == RAF_LINK_CAN) ? raf_com_can_is_healthy()
                                  : raf_com_uart_is_healthy();
}

static esp_err_t write_to_link(raf_com_link_type_t link, const char *str)
{
    return (link == RAF_LINK_CAN) ? raf_com_can_write_str(str)
                                  : raf_com_uart_write_str(str);
}

static void link_tx_task(void *arg)
{
    (void)arg;

    while (s_running) {
        size_t item_size = 0;
        char *item = (char *)raf_rb_receive(&s_tx_rb, &item_size, 50);
        if (item == NULL) {
            continue;
        }

        raf_com_link_type_t primary;
        xSemaphoreTake(s_lock, portMAX_DELAY);
        primary = s_active;
        xSemaphoreGive(s_lock);

        esp_err_t err = write_to_link(primary, item);
        if (err != ESP_OK) {
            const raf_com_link_type_t fallback =
                (primary == RAF_LINK_CAN) ? RAF_LINK_UART : RAF_LINK_CAN;

            if (is_link_healthy(fallback)) {
                ESP_LOGW(TAG, "TX %s gagal (%s), fallback ke %s",
                         raf_com_link_name(primary),
                         esp_err_to_name(err),
                         raf_com_link_name(fallback));
                err = write_to_link(fallback, item);
                if (err == ESP_OK) {
                    xSemaphoreTake(s_lock, portMAX_DELAY);
                    s_active = fallback;
                    s_stats.fallbacks++;
                    xSemaphoreGive(s_lock);
                }
            }
        }

        if (err == ESP_OK) {
            xSemaphoreTake(s_lock, portMAX_DELAY);
            s_stats.tx_sent++;
            xSemaphoreGive(s_lock);
        } else {
            ESP_LOGW(TAG, "TX drop (%s)", esp_err_to_name(err));
        }

        raf_rb_free(&s_tx_rb, item);
    }

    s_tx_task = NULL;
    vTaskDelete(NULL);
}

static void handle_rx_from(const char *line, raf_com_link_type_t src)
{
    if (line == NULL || line[0] == '\0') {
        return;
    }

    if (strcasecmp(line, "C01") == 0) {
        esp_err_t err = raf_com_link_select(RAF_LINK_UART);
        if (err == ESP_OK) {
            (void)raf_com_link_send("{\"ack\":\"C01\",\"link\":\"UART\"}\r\n");
        } else {
            (void)raf_com_link_send("{\"warn\":\"C01_UART_NA\",\"link\":\"CAN\"}\r\n");
        }
        return;
    }

    if (strcasecmp(line, "C02") == 0) {
        esp_err_t err = raf_com_link_select(RAF_LINK_CAN);
        if (err == ESP_OK) {
            (void)raf_com_link_send("{\"ack\":\"C02\",\"link\":\"CAN\"}\r\n");
        } else {
            (void)raf_com_link_send("{\"warn\":\"C02_CAN_NA\",\"link\":\"UART\"}\r\n");
        }
        return;
    }

    if (s_rx_cb != NULL) {
        s_rx_cb(line, src, s_rx_ctx);
    }
}

static void on_uart_rx(const char *line, void *ctx)
{
    (void)ctx;
    handle_rx_from(line, RAF_LINK_UART);
}

static void on_can_rx(const char *line, void *ctx)
{
    (void)ctx;
    handle_rx_from(line, RAF_LINK_CAN);
}

esp_err_t raf_com_link_init(void)
{
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = raf_rb_init(&s_tx_rb, LINK_TX_RINGBUF_BYTES);
    if (err != ESP_OK) {
        vSemaphoreDelete(s_lock);
        s_lock = NULL;
        return err;
    }

    memset(&s_stats, 0, sizeof(s_stats));
    s_active = raf_com_uart_is_healthy() ? RAF_LINK_UART
             : (raf_com_can_is_healthy() ? RAF_LINK_CAN : RAF_LINK_UART);

    (void)raf_com_uart_set_rx_cb(on_uart_rx, NULL);
    (void)raf_com_can_set_rx_cb(on_can_rx, NULL);

    s_initialized = true;
    ESP_LOGI(TAG, "init OK (default=%s, ringbuf=%d B)",
             raf_com_link_name(s_active), LINK_TX_RINGBUF_BYTES);
    return ESP_OK;
}

esp_err_t raf_com_link_start(void)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_running) {
        return ESP_OK;
    }

    s_running = true;
    if (xTaskCreate(link_tx_task, "raf_link_tx", LINK_TX_TASK_STACK, NULL,
                    3, &s_tx_task) != pdPASS) {
        s_running = false;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t raf_com_link_stop(void)
{
    if (!s_running) {
        return ESP_OK;
    }

    s_running = false;
    for (int i = 0; i < 20 && s_tx_task != NULL; i++) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    return ESP_OK;
}

esp_err_t raf_com_link_deinit(void)
{
    if (!s_initialized) {
        return ESP_OK;
    }

    (void)raf_com_uart_set_rx_cb(NULL, NULL);
    (void)raf_com_can_set_rx_cb(NULL, NULL);

    raf_rb_deinit(&s_tx_rb);
    if (s_lock != NULL) {
        vSemaphoreDelete(s_lock);
        s_lock = NULL;
    }
    s_initialized = false;
    return ESP_OK;
}

esp_err_t raf_com_link_set_rx_cb(raf_com_link_rx_cb_t cb, void *ctx)
{
    s_rx_cb = cb;
    s_rx_ctx = ctx;
    return ESP_OK;
}

esp_err_t raf_com_link_send(const char *str)
{
    if (!s_initialized || !raf_rb_is_ready(&s_tx_rb)) {
        return ESP_ERR_INVALID_STATE;
    }
    if (str == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    const size_t len = strlen(str) + 1;
    if (len > LINK_TX_ITEM_MAX) {
        return ESP_ERR_INVALID_SIZE;
    }

    if (!raf_rb_send(&s_tx_rb, str, len, 0)) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_stats.tx_dropped++;
        xSemaphoreGive(s_lock);
        return ESP_ERR_NO_MEM;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_stats.tx_queued++;
    xSemaphoreGive(s_lock);
    return ESP_OK;
}

esp_err_t raf_com_link_select(raf_com_link_type_t target)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    if (!is_link_healthy(target)) {
        const raf_com_link_type_t alt =
            (target == RAF_LINK_CAN) ? RAF_LINK_UART : RAF_LINK_CAN;

        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (is_link_healthy(alt)) {
            s_active = alt;
        }
        s_stats.fallbacks++;
        const raf_com_link_type_t kept = s_active;
        xSemaphoreGive(s_lock);

        ESP_LOGW(TAG, "request %s tidak terdeteksi, tetap pakai %s",
                 raf_com_link_name(target), raf_com_link_name(kept));
        return ESP_ERR_NOT_FOUND;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_active = target;
    xSemaphoreGive(s_lock);

    ESP_LOGI(TAG, "transport aktif -> %s", raf_com_link_name(target));
    return ESP_OK;
}

raf_com_link_type_t raf_com_link_get_active(void)
{
    raf_com_link_type_t cur;
    if (s_lock == NULL) {
        return s_active;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    cur = s_active;
    xSemaphoreGive(s_lock);
    return cur;
}

const char *raf_com_link_name(raf_com_link_type_t link)
{
    return (link == RAF_LINK_CAN) ? "CAN" : "UART";
}

raf_com_link_stats_t raf_com_link_get_stats(void)
{
    raf_com_link_stats_t snap;
    if (s_lock == NULL) {
        memset(&snap, 0, sizeof(snap));
        return snap;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    snap = s_stats;
    snap.active_link = s_active;
    xSemaphoreGive(s_lock);
    return snap;
}
