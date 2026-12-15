/*
 * SPDX-FileCopyrightText: 2026 @rafdi
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file   mod_lcd.h
 * @author @rafdi
 * @brief  Modul LCD HD44780 16x2 via PCF8574 (I2C_NUM_0, addr 0x27/0x3F).
 *
 * Struktur modul:
 *  - mod_lcd_init()       : auto-probe 0x27/0x3F, init 4-bit, muat CGRAM.
 *  - mod_lcd_task()       : refresh status WiFi/MQTT/Relay & Accel X/Y/Z.
 *  - mod_lcd_is_healthy() : status kesiapan perangkat LCD.
 */

#ifndef MAIN_MOD_LCD_H_
#define MAIN_MOD_LCD_H_

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t mod_lcd_init(void);
void      mod_lcd_task(void *arg);
bool      mod_lcd_is_healthy(void);

#ifdef __cplusplus
}
#endif

#endif /* MAIN_MOD_LCD_H_ */
