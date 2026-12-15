/*
 * mod_lcd.h
 *
 *  Fase 4 - Modul LCD HD44780 16x2 + PCF8574 (I2C_NUM_0)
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
