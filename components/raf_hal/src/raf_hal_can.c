/*
 * raf_hal_can.c
 *
 *  RAF HAL - ESP32 TWAI (CAN Bus) Hardware Abstraction (ESP-IDF 6.0)
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#include "raf_hal_can.h"

#include <string.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_twai.h"
#include "esp_twai_onchip.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

static const char *TAG = "RAF_HAL_CAN";

static twai_node_handle_t s_node = NULL;
static QueueHandle_t      s_rx_queue = NULL;

static bool IRAM_ATTR on_twai_rx_done(twai_node_handle_t handle,
                                      const twai_rx_done_event_data_t *edata,
                                      void *user_ctx)
{
    (void)edata;
    (void)user_ctx;

    uint8_t buf[8] = {0};
    twai_frame_t rx_frame = {
        .buffer     = buf,
        .buffer_len = sizeof(buf),
    };

    if (twai_node_receive_from_isr(handle, &rx_frame) != ESP_OK) {
        return false;
    }
    if (rx_frame.header.rtr || s_rx_queue == NULL) {
        return false;
    }

    const uint16_t dlc_len = twaifd_dlc2len(rx_frame.header.dlc);
    if (dlc_len == 0) {
        return false;
    }

    raf_hal_can_frame_t item = {
        .id  = rx_frame.header.id,
        .len = (uint8_t)((dlc_len <= 8U) ? dlc_len : 8U),
    };
    memcpy(item.data, buf, item.len);

    BaseType_t hp_woken = pdFALSE;
    (void)xQueueSendFromISR(s_rx_queue, &item, &hp_woken);
    return (hp_woken == pdTRUE);
}

esp_err_t raf_hal_can_init(const raf_hal_can_cfg_t *cfg)
{
    if (cfg == NULL || cfg->tx_pin < 0 || cfg->rx_pin < 0 ||
        cfg->tx_pin == cfg->rx_pin) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_node != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    const size_t q_len = (cfg->rx_queue_len > 0) ? cfg->rx_queue_len : 16U;
    s_rx_queue = xQueueCreate((UBaseType_t)q_len, sizeof(raf_hal_can_frame_t));
    if (s_rx_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    const uint32_t kbps = (cfg->bitrate_kbps > 0) ? cfg->bitrate_kbps : 500U;
    const twai_onchip_node_config_t n_cfg = {
        .io_cfg = {
            .tx                = (gpio_num_t)cfg->tx_pin,
            .rx                = (gpio_num_t)cfg->rx_pin,
            .quanta_clk_out    = GPIO_NUM_NC,
            .bus_off_indicator = GPIO_NUM_NC,
        },
        .bit_timing = {
            .bitrate = kbps * 1000U,
        },
        .fail_retry_cnt = 1,
        .tx_queue_depth = (cfg->tx_queue_depth > 0) ? cfg->tx_queue_depth : 8U,
    };

    esp_err_t err = twai_new_node_onchip(&n_cfg, &s_node);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "twai_new_node_onchip failed: %s", esp_err_to_name(err));
        vQueueDelete(s_rx_queue);
        s_rx_queue = NULL;
        return err;
    }

    const twai_event_callbacks_t cbs = {
        .on_rx_done = on_twai_rx_done,
    };
    err = twai_node_register_event_callbacks(s_node, &cbs, NULL);
    if (err == ESP_OK) {
        err = twai_node_enable(s_node);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "TWAI enable failed: %s", esp_err_to_name(err));
        (void)twai_node_delete(s_node);
        s_node = NULL;
        vQueueDelete(s_rx_queue);
        s_rx_queue = NULL;
        return err;
    }

    return ESP_OK;
}

esp_err_t raf_hal_can_deinit(void)
{
    if (s_node != NULL) {
        (void)twai_node_disable(s_node);
        (void)twai_node_delete(s_node);
        s_node = NULL;
    }
    if (s_rx_queue != NULL) {
        vQueueDelete(s_rx_queue);
        s_rx_queue = NULL;
    }
    return ESP_OK;
}

esp_err_t raf_hal_can_receive(raf_hal_can_frame_t *out, uint32_t timeout_ms)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_rx_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    TickType_t ticks = (timeout_ms == 0) ? 0 : pdMS_TO_TICKS(timeout_ms);
    if (xQueueReceive(s_rx_queue, out, ticks) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
}

esp_err_t raf_hal_can_transmit(const raf_hal_can_frame_t *frame,
                               uint32_t timeout_ms)
{
    if (frame == NULL || frame->len > 8U) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_node == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    twai_node_status_t st;
    if (twai_node_get_info(s_node, &st, NULL) != ESP_OK ||
        st.state == TWAI_ERROR_BUS_OFF) {
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t payload[8] = {0};
    if (frame->len > 0) {
        memcpy(payload, frame->data, frame->len);
    }

    twai_frame_t twai_f = {
        .header = {
            .id  = frame->id,
            .dlc = (uint16_t)frame->len,
        },
        .buffer     = payload,
        .buffer_len = frame->len,
    };

    esp_err_t err = twai_node_transmit(s_node, &twai_f, (int)timeout_ms);
    if (err == ESP_OK) {
        err = twai_node_transmit_wait_all_done(s_node, (int)timeout_ms);
    }
    return err;
}

bool raf_hal_can_is_bus_ok(void)
{
    if (s_node == NULL) {
        return false;
    }
    twai_node_status_t st;
    if (twai_node_get_info(s_node, &st, NULL) != ESP_OK) {
        return false;
    }
    return (st.state != TWAI_ERROR_BUS_OFF);
}
