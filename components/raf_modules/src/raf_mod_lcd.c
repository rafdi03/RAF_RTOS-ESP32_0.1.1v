/*
 * raf_mod_lcd.c
 *
 *  RAF Modules - Generic HD44780 16x2 LCD Device Driver Implementation (Layer 2)
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#include "raf_mod_lcd.h"

#include <string.h>

#include "esp_log.h"

#include "raf_hal_sys.h"

static const char *TAG = "RAF_MOD_LCD";

#define LCD_BIT_RS        0x01
#define LCD_BIT_EN        0x04
#define LCD_BIT_BACKLIGHT 0x08

static esp_err_t pcf_write(const raf_lcd_t *dev, uint8_t data)
{
    const uint8_t b = (uint8_t)(data | LCD_BIT_BACKLIGHT);
    return raf_hal_i2c_write(dev->i2c_dev, &b, 1, 50);
}

static void lcd_pulse_en(const raf_lcd_t *dev, uint8_t data)
{
    (void)pcf_write(dev, (uint8_t)(data | LCD_BIT_EN));
    raf_hal_delay_us(1);
    (void)pcf_write(dev, (uint8_t)(data & ~LCD_BIT_EN));
    raf_hal_delay_us(45);
}

static void lcd_write4(const raf_lcd_t *dev, uint8_t nibble, uint8_t mode)
{
    const uint8_t val = (uint8_t)((nibble & 0xF0) | mode);
    (void)pcf_write(dev, val);
    lcd_pulse_en(dev, val);
}

static void lcd_send_byte(const raf_lcd_t *dev, uint8_t val, uint8_t mode)
{
    lcd_write4(dev, (uint8_t)(val & 0xF0), mode);
    lcd_write4(dev, (uint8_t)((val << 4) & 0xF0), mode);
}

static void lcd_cmd(const raf_lcd_t *dev, uint8_t cmd)
{
    lcd_send_byte(dev, cmd, 0);
}

static void lcd_data(const raf_lcd_t *dev, uint8_t ch)
{
    lcd_send_byte(dev, ch, LCD_BIT_RS);
}

static void lcd_set_cursor(const raf_lcd_t *dev, uint8_t col, uint8_t row)
{
    static const uint8_t row_off[2] = { 0x00, 0x40 };
    lcd_cmd(dev, (uint8_t)(0x80 | (col + row_off[row & 0x01])));
}

static void lcd_hw_init(raf_lcd_t *dev)
{
    raf_hal_delay_ms(60);
    lcd_write4(dev, 0x30, 0);
    raf_hal_delay_us(5000);
    lcd_write4(dev, 0x30, 0);
    raf_hal_delay_us(200);
    lcd_write4(dev, 0x30, 0);
    raf_hal_delay_us(200);
    lcd_write4(dev, 0x20, 0);
    raf_hal_delay_us(200);

    lcd_cmd(dev, 0x28);
    lcd_cmd(dev, 0x0C);
    lcd_cmd(dev, 0x06);
    lcd_cmd(dev, 0x01);
    raf_hal_delay_us(2500);

    memset(dev->prev_line, 0, sizeof(dev->prev_line));
}

esp_err_t raf_lcd_configure(raf_lcd_t *dev, const raf_lcd_cfg_t *cfg)
{
    if (dev == NULL || cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(dev, 0, sizeof(*dev));
    dev->cfg = *cfg;
    dev->configured = true;
    return ESP_OK;
}

esp_err_t raf_lcd_init(raf_lcd_t *dev)
{
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!dev->configured) {
        return ESP_ERR_INVALID_STATE;
    }
    if (dev->i2c_dev != NULL) {
        return ESP_OK;
    }

    uint8_t addr = dev->cfg.i2c_addr;
    raf_hal_i2c_cfg_t icfg = {
        .port    = dev->cfg.i2c_port,
        .sda_pin = dev->cfg.sda_pin,
        .scl_pin = dev->cfg.scl_pin,
        .addr    = addr,
        .clk_hz  = 100000U,
    };

    esp_err_t err = raf_hal_i2c_dev_init(&icfg, &dev->i2c_dev);
    if (err != ESP_OK) {
        const uint8_t alt = (addr == 0x27) ? 0x3F : 0x27;
        icfg.addr = alt;
        if (raf_hal_i2c_dev_init(&icfg, &dev->i2c_dev) == ESP_OK) {
            addr = alt;
            err = ESP_OK;
        }
    }

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "LCD tidak terdeteksi di 0x27/0x3F (SDA=%d, SCL=%d)",
                 dev->cfg.sda_pin, dev->cfg.scl_pin);
        return err;
    }

    dev->active_addr = addr;
    lcd_hw_init(dev);

    ESP_LOGI(TAG, "init OK (I2C%d SDA=%d SCL=%d addr=0x%02X)",
             dev->cfg.i2c_port, dev->cfg.sda_pin, dev->cfg.scl_pin,
             dev->active_addr);
    return ESP_OK;
}

esp_err_t raf_lcd_deinit(raf_lcd_t *dev)
{
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (dev->i2c_dev != NULL) {
        (void)raf_hal_i2c_dev_deinit(dev->i2c_dev);
        dev->i2c_dev = NULL;
    }
    return ESP_OK;
}

esp_err_t raf_lcd_load_custom_char(raf_lcd_t *dev, uint8_t slot,
                                   const uint8_t bitmap[8])
{
    if (dev == NULL || bitmap == NULL || slot > 7U) {
        return ESP_ERR_INVALID_ARG;
    }
    if (dev->i2c_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    lcd_cmd(dev, (uint8_t)(0x40 | (slot << 3)));
    for (uint8_t r = 0; r < 8; r++) {
        lcd_data(dev, bitmap[r]);
    }
    return ESP_OK;
}

esp_err_t raf_lcd_write_line(raf_lcd_t *dev, uint8_t row, const char *text)
{
    if (dev == NULL || row >= 2U) {
        return ESP_ERR_INVALID_ARG;
    }
    if (dev->i2c_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    char padded[17];
    memset(padded, ' ', 16);
    padded[16] = '\0';

    if (text != NULL) {
        size_t n = strlen(text);
        if (n > 16U) {
            n = 16U;
        }
        memcpy(padded, text, n);
    }

    if (memcmp(padded, dev->prev_line[row], 16) == 0) {
        return ESP_OK;
    }

    lcd_set_cursor(dev, 0, row);
    for (int i = 0; i < 16; i++) {
        lcd_data(dev, (uint8_t)padded[i]);
    }
    memcpy(dev->prev_line[row], padded, 17);
    return ESP_OK;
}

esp_err_t raf_lcd_clear(raf_lcd_t *dev)
{
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (dev->i2c_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    lcd_cmd(dev, 0x01);
    raf_hal_delay_us(2500);
    memset(dev->prev_line, 0, sizeof(dev->prev_line));
    return ESP_OK;
}

bool raf_lcd_is_healthy(const raf_lcd_t *dev)
{
    return (dev != NULL) && (dev->i2c_dev != NULL);
}
