/*
 * raf_hal_uart.c
 *
 *  RAF HAL - ESP32 UART Hardware Driver Wrapper
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#include "raf_hal_uart.h"

#include "driver/uart.h"
#include "freertos/FreeRTOS.h"

esp_err_t raf_hal_uart_init(const raf_hal_uart_cfg_t *cfg)
{
    if (cfg == NULL || cfg->baud <= 0 || cfg->rx_buf_size == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    const uart_config_t ucfg = {
        .baud_rate  = cfg->baud,
        .data_bits  = UART_DATA_8_BITS,
        .parity     = UART_PARITY_DISABLE,
        .stop_bits  = UART_STOP_BITS_1,
        .flow_ctrl  = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    esp_err_t err = uart_driver_install((uart_port_t)cfg->port,
                                        (int)cfg->rx_buf_size, 0, 0, NULL, 0);
    if (err != ESP_OK) {
        return err;
    }

    err = uart_param_config((uart_port_t)cfg->port, &ucfg);
    if (err == ESP_OK) {
        err = uart_set_pin((uart_port_t)cfg->port,
                           cfg->tx_pin, cfg->rx_pin,
                           UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    }
    if (err != ESP_OK) {
        (void)uart_driver_delete((uart_port_t)cfg->port);
    }
    return err;
}

esp_err_t raf_hal_uart_deinit(int port)
{
    return uart_driver_delete((uart_port_t)port);
}

int raf_hal_uart_read(int port, uint8_t *buf, size_t max_len,
                      uint32_t timeout_ms)
{
    if (buf == NULL || max_len == 0) {
        return -1;
    }
    TickType_t ticks = (timeout_ms == 0) ? 0 : pdMS_TO_TICKS(timeout_ms);
    return uart_read_bytes((uart_port_t)port, buf, (uint32_t)max_len, ticks);
}

int raf_hal_uart_write(int port, const uint8_t *buf, size_t len)
{
    if (buf == NULL || len == 0) {
        return 0;
    }
    return uart_write_bytes((uart_port_t)port, buf, len);
}

size_t raf_hal_uart_available(int port)
{
    size_t buffered = 0;
    if (uart_get_buffered_data_len((uart_port_t)port, &buffered) != ESP_OK) {
        return 0;
    }
    return buffered;
}
