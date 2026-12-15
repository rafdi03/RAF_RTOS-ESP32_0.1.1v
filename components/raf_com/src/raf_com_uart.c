/*
 * raf_com_uart.c
 *
 *  RAF Com - Non-Blocking UART Implementation
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#include "raf_com_uart.h"

#include <string.h>

#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "RAF_UART";

#define UART_RX_BUF_SIZE 512
#define UART_LINE_MAX    96
#define UART_TASK_STACK  3072

static bool                 s_enabled = false;
static bool                 s_initialized = false;
static volatile bool        s_running = false;
static int                  s_port = 1;
static TaskHandle_t         s_task = NULL;
static SemaphoreHandle_t    s_tx_lock = NULL;
static raf_com_uart_rx_cb_t s_rx_cb = NULL;
static void                *s_rx_ctx = NULL;
static char                 s_rx_line[UART_LINE_MAX];
static size_t               s_rx_len = 0;

static void uart_rx_task(void *arg)
{
    (void)arg;

    while (s_running) {
        size_t buffered = 0;
        if (uart_get_buffered_data_len((uart_port_t)s_port, &buffered) == ESP_OK &&
            buffered > 400U) {
            ESP_LOGW(TAG, "RX buffer hampir penuh: %u byte", (unsigned)buffered);
        }

        uint8_t rx_buf[64];
        int n = uart_read_bytes((uart_port_t)s_port, rx_buf, sizeof(rx_buf), 0);
        for (int i = 0; i < n; i++) {
            const char ch = (char)rx_buf[i];
            if (ch == '\r' || ch == '\n') {
                if (s_rx_len > 0) {
                    s_rx_line[s_rx_len] = '\0';
                    if (s_rx_cb != NULL) {
                        s_rx_cb(s_rx_line, s_rx_ctx);
                    }
                    s_rx_len = 0;
                }
            } else if (s_rx_len < sizeof(s_rx_line) - 1) {
                s_rx_line[s_rx_len++] = ch;
            } else {
                ESP_LOGW(TAG, "baris RX melebihi %u byte, di-reset",
                         (unsigned)(sizeof(s_rx_line) - 1));
                s_rx_len = 0;
            }
        }

        vTaskDelay(pdMS_TO_TICKS(50));
    }

    s_task = NULL;
    vTaskDelete(NULL);
}

esp_err_t raf_com_uart_init(const raf_com_cfg_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    s_enabled = cfg->uart.enabled;
    if (!s_enabled) {
        return ESP_OK;
    }

    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    if (cfg->uart.baud <= 0) {
        ESP_LOGE(TAG, "uart.baud harus > 0");
        return ESP_ERR_INVALID_ARG;
    }

    s_tx_lock = xSemaphoreCreateMutex();
    if (s_tx_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    s_port = cfg->uart.port_num;
    const uart_config_t ucfg = {
        .baud_rate  = cfg->uart.baud,
        .data_bits  = UART_DATA_8_BITS,
        .parity     = UART_PARITY_DISABLE,
        .stop_bits  = UART_STOP_BITS_1,
        .flow_ctrl  = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    esp_err_t err = uart_driver_install((uart_port_t)s_port,
                                        UART_RX_BUF_SIZE, 0, 0, NULL, 0);
    if (err != ESP_OK) {
        vSemaphoreDelete(s_tx_lock);
        s_tx_lock = NULL;
        return err;
    }

    err = uart_param_config((uart_port_t)s_port, &ucfg);
    if (err == ESP_OK) {
        err = uart_set_pin((uart_port_t)s_port,
                           cfg->uart.tx_pin, cfg->uart.rx_pin,
                           UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    }
    if (err != ESP_OK) {
        uart_driver_delete((uart_port_t)s_port);
        vSemaphoreDelete(s_tx_lock);
        s_tx_lock = NULL;
        return err;
    }

    s_rx_len = 0;
    s_initialized = true;
    ESP_LOGI(TAG, "init OK (UART%d TX=%d RX=%d baud=%d)",
             s_port, cfg->uart.tx_pin, cfg->uart.rx_pin, cfg->uart.baud);
    return ESP_OK;
}

esp_err_t raf_com_uart_start(void)
{
    if (!s_enabled) {
        return ESP_OK;
    }
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_running) {
        return ESP_OK;
    }

    s_running = true;
    if (xTaskCreate(uart_rx_task, "raf_uart", UART_TASK_STACK, NULL,
                    3, &s_task) != pdPASS) {
        s_running = false;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t raf_com_uart_stop(void)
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

esp_err_t raf_com_uart_deinit(void)
{
    if (!s_initialized) {
        return ESP_OK;
    }
    (void)uart_driver_delete((uart_port_t)s_port);
    if (s_tx_lock != NULL) {
        vSemaphoreDelete(s_tx_lock);
        s_tx_lock = NULL;
    }
    s_initialized = false;
    return ESP_OK;
}

esp_err_t raf_com_uart_set_rx_cb(raf_com_uart_rx_cb_t cb, void *ctx)
{
    s_rx_cb = cb;
    s_rx_ctx = ctx;
    return ESP_OK;
}

esp_err_t raf_com_uart_write_str(const char *str)
{
    if (!s_enabled || !s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (str == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    xSemaphoreTake(s_tx_lock, portMAX_DELAY);
    const int written = uart_write_bytes((uart_port_t)s_port, str, strlen(str));
    xSemaphoreGive(s_tx_lock);

    return (written >= 0) ? ESP_OK : ESP_FAIL;
}

bool raf_com_uart_is_healthy(void)
{
    return s_enabled && s_initialized;
}
