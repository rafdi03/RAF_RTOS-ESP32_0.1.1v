/*
 * raf_hal_uart.h
 *
 *  RAF HAL - UART Hardware Abstraction
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#ifndef RAF_HAL_UART_H_
#define RAF_HAL_UART_H_

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int    port;
    int    tx_pin;
    int    rx_pin;
    int    baud;
    size_t rx_buf_size;
} raf_hal_uart_cfg_t;

esp_err_t raf_hal_uart_init(const raf_hal_uart_cfg_t *cfg);
esp_err_t raf_hal_uart_deinit(int port);
int       raf_hal_uart_read(int port, uint8_t *buf, size_t max_len,
                            uint32_t timeout_ms);
int       raf_hal_uart_write(int port, const uint8_t *buf, size_t len);
size_t    raf_hal_uart_available(int port);

#ifdef __cplusplus
}
#endif

#endif /* RAF_HAL_UART_H_ */
