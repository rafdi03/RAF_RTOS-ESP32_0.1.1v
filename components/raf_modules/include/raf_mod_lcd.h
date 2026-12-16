/*
 * raf_mod_lcd.h
 *
 *  RAF Modules - Generic HD44780 16x2 LCD Device Driver (Handle-Based, Layer 2)
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#ifndef RAF_MOD_LCD_H_
#define RAF_MOD_LCD_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "raf_hal_i2c.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int     i2c_port;
    int     sda_pin;
    int     scl_pin;
    uint8_t i2c_addr;
} raf_lcd_cfg_t;

typedef struct {
    raf_lcd_cfg_t     cfg;
    bool              configured;
    raf_hal_i2c_dev_t i2c_dev;
    uint8_t           active_addr;
    char              prev_line[2][17];
} raf_lcd_t;

esp_err_t raf_lcd_configure(raf_lcd_t *dev, const raf_lcd_cfg_t *cfg);
esp_err_t raf_lcd_init(raf_lcd_t *dev);
esp_err_t raf_lcd_deinit(raf_lcd_t *dev);
esp_err_t raf_lcd_load_custom_char(raf_lcd_t *dev, uint8_t slot,
                                   const uint8_t bitmap[8]);
esp_err_t raf_lcd_write_line(raf_lcd_t *dev, uint8_t row, const char *text);
esp_err_t raf_lcd_clear(raf_lcd_t *dev);
bool      raf_lcd_is_healthy(const raf_lcd_t *dev);

#ifdef __cplusplus
}
#endif

#endif /* RAF_MOD_LCD_H_ */
