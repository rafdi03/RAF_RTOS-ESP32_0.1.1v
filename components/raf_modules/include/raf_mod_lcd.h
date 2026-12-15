/*
 * raf_mod_lcd.h
 *
 *  RAF Modules - Generic HD44780 16x2 LCD (PCF8574 I2C)
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#ifndef RAF_MOD_LCD_H_
#define RAF_MOD_LCD_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int     i2c_port;
    int     sda_pin;
    int     scl_pin;
    uint8_t i2c_addr;
} raf_mod_lcd_cfg_t;

typedef struct {
    bool     wifi_connected;
    bool     mqtt_connected;
    uint32_t buffer_count;
    uint32_t uptime_s;
    bool     has_relay;
    bool     relay_on;
    bool     imu_valid;
    float    ax;
    float    ay;
    float    az;
    float    mag_g;
    bool     imu_alert;
} raf_mod_lcd_view_t;

typedef void (*raf_mod_lcd_view_fn_t)(raf_mod_lcd_view_t *out, void *ctx);

esp_err_t raf_mod_lcd_configure(const raf_mod_lcd_cfg_t *cfg);
esp_err_t raf_mod_lcd_set_view_fn(raf_mod_lcd_view_fn_t fn, void *ctx);
esp_err_t raf_mod_lcd_init(void);
void      raf_mod_lcd_task(void *arg);
bool      raf_mod_lcd_is_healthy(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_MOD_LCD_H_ */
