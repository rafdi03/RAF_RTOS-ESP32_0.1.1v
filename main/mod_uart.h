/*
 * SPDX-FileCopyrightText: 2026 @rafdi
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file   mod_uart.h
 * @author @rafdi
 * @brief  Modul komunikasi serial UART1 (TX=18, RX=5, 115200 bps).
 *
 * Struktur modul:
 *  - mod_uart_init()       : install driver UART1 dan konfigurasi pin.
 *  - mod_uart_task()       : RX parser non-blocking + TX telemetri JSON 1 s.
 *  - mod_uart_is_healthy() : status kesiapan driver UART1.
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
