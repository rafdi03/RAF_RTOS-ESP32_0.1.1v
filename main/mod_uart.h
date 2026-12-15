/*
 * mod_uart.h
 *
 *  Fase 4 - Modul UART1 (TX=18, RX=5, 115200 bps)
 */

#ifndef MAIN_MOD_UART_H_
#define MAIN_MOD_UART_H_

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t mod_uart_init(void);
void      mod_uart_task(void *arg);
bool      mod_uart_is_healthy(void);

#ifdef __cplusplus
}
#endif

#endif /* MAIN_MOD_UART_H_ */
