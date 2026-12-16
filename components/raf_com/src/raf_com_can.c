/*
 * raf_com_can.c
 *
 *  RAF Com - Non-Blocking CAN Bus Service (via RAF HAL)
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#include "raf_com_can.h"

#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "raf_hal_can.h"

static const char *TAG = "RAF_CAN";

#define CAN_TASK_STACK   3072
#define CAN_RX_QUEUE_LEN 16
#define CAN_TX_TIMEOUT   100

static bool                s_enabled = false;
static bool                s_initialized = false;
static volatile bool       s_running = false;
static uint32_t            s_tx_id = 0x120;
static uint32_t            s_rx_id = 0x121;
static TaskHandle_t        s_task = NULL;
static SemaphoreHandle_t   s_tx_lock = NULL;
static raf_com_can_rx_cb_t s_rx_cb = NULL;
static void               *s_rx_ctx = NULL;

static void can_rx_task(void *arg)
{
    (void)arg;
    raf_hal_can_frame_t item;

    while (s_running) {
        if (raf_hal_can_receive(&item, 50) != ESP_OK) {
            continue;
        }
        if (s_rx_id != 0 && item.id != s_rx_id) {
            continue;
        }

        char line[9];
        size_t len = (item.len <= 8) ? item.len : 8;
        memcpy(line, item.data, len);
        line[len] = '\0';

        while (len > 0 && (line[len - 1] == '\r' ||
                           line[len - 1] == '\n' ||
                           line[len - 1] == '\0')) {
            line[--len] = '\0';
        }

        if (len > 0 && s_rx_cb != NULL) {
            s_rx_cb(line, s_rx_ctx);
        }
    }

    s_task = NULL;
    vTaskDelete(NULL);
}

esp_err_t raf_com_can_init(const raf_com_cfg_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    s_enabled = cfg->can.enabled;
    if (!s_enabled) {
        ESP_LOGI(TAG, "CAN dinonaktifkan (fallback UART siap)");
        return ESP_OK;
    }

    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    if (cfg->can.tx_pin < 0 || cfg->can.rx_pin < 0 ||
        cfg->can.tx_pin == cfg->can.rx_pin) {
        ESP_LOGW(TAG, "Pin CAN tidak valid; CAN nonaktif");
        s_enabled = false;
        return ESP_OK;
    }

    s_tx_lock = xSemaphoreCreateMutex();
    if (s_tx_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    s_tx_id = cfg->can.tx_id;
    s_rx_id = cfg->can.rx_id;

    const uint32_t kbps = (cfg->can.bitrate_kbps > 0) ? cfg->can.bitrate_kbps : 500U;
    const raf_hal_can_cfg_t hcfg = {
        .tx_pin         = cfg->can.tx_pin,
        .rx_pin         = cfg->can.rx_pin,
        .bitrate_kbps   = kbps,
        .tx_queue_depth = 8U,
        .rx_queue_len   = CAN_RX_QUEUE_LEN,
    };

    esp_err_t err = raf_hal_can_init(&hcfg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "HAL CAN init gagal (%s); CAN nonaktif",
                 esp_err_to_name(err));
        vSemaphoreDelete(s_tx_lock);
        s_tx_lock = NULL;
        s_enabled = false;
        return ESP_OK;
    }

    s_initialized = true;
    ESP_LOGI(TAG, "init OK (TX=%d RX=%d bitrate=%lu kbps)",
             cfg->can.tx_pin, cfg->can.rx_pin, (unsigned long)kbps);
    return ESP_OK;
}

esp_err_t raf_com_can_start(void)
{
    if (!s_enabled || !s_initialized) {
        return ESP_OK;
    }
    if (s_running) {
        return ESP_OK;
    }

    s_running = true;
    if (xTaskCreate(can_rx_task, "raf_can", CAN_TASK_STACK, NULL,
                    3, &s_task) != pdPASS) {
        s_running = false;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t raf_com_can_stop(void)
{
    if (!s_enabled || !s_running) {
        return ESP_OK;
    }

    s_running = false;
    for (int i = 0; i < 20 && s_task != NULL; i++) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    return ESP_OK;
}

esp_err_t raf_com_can_deinit(void)
{
    if (!s_initialized) {
        return ESP_OK;
    }
    (void)raf_hal_can_deinit();
    if (s_tx_lock != NULL) {
        vSemaphoreDelete(s_tx_lock);
        s_tx_lock = NULL;
    }
    s_initialized = false;
    return ESP_OK;
}

esp_err_t raf_com_can_set_rx_cb(raf_com_can_rx_cb_t cb, void *ctx)
{
    s_rx_cb = cb;
    s_rx_ctx = ctx;
    return ESP_OK;
}

esp_err_t raf_com_can_write_str(const char *str)
{
    if (!s_enabled || !s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (str == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!raf_hal_can_is_bus_ok()) {
        return ESP_ERR_INVALID_STATE;
    }

    const size_t total = strlen(str);
    if (total == 0) {
        return ESP_OK;
    }

    xSemaphoreTake(s_tx_lock, portMAX_DELAY);
    esp_err_t err = ESP_OK;
    size_t offset = 0;

    while (offset < total) {
        const size_t chunk = ((total - offset) > 8U) ? 8U : (total - offset);
        raf_hal_can_frame_t frame = {
            .id  = s_tx_id,
            .len = (uint8_t)chunk,
        };
        memcpy(frame.data, str + offset, chunk);

        err = raf_hal_can_transmit(&frame, CAN_TX_TIMEOUT);
        if (err != ESP_OK) {
            break;
        }
        offset += chunk;
    }

    xSemaphoreGive(s_tx_lock);
    return err;
}

bool raf_com_can_is_healthy(void)
{
    if (!s_enabled || !s_initialized) {
        return false;
    }
    return raf_hal_can_is_bus_ok();
}
