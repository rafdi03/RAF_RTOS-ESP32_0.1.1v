/*
 * raf_com_uart.h
 *
 *  RAF Com - Non-Blocking UART Communication
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#ifndef RAF_COM_UART_H_
#define RAF_COM_UART_H_

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

#include "raf_com_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*raf_com_uart_rx_cb_t)(const char *line, void *ctx);

esp_err_t raf_com_uart_init(const raf_com_cfg_t *cfg);
esp_err_t raf_com_uart_start(void);
esp_err_t raf_com_uart_stop(void);
esp_err_t raf_com_uart_deinit(void);

/**
 * @brief Register callback for each RX line (delimited by CR/LF).
 *
 * STABILITY: EXTENDED (v1.x).
 */
esp_err_t raf_com_uart_set_rx_cb(raf_com_uart_rx_cb_t cb, void *ctx);

/**
 * @brief Send null-terminated string to UART in a thread-safe manner.
 *
 * STABILITY: EXTENDED (v1.x).
 */
esp_err_t raf_com_uart_write_str(const char *str);

bool raf_com_uart_is_healthy(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_UART_H_ */
