/*
 * SPDX-FileCopyrightText: 2026 @rafdi
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file   mod_lcd.c
 * @author @rafdi
 * @brief  Implementasi driver LCD 16x2 PCF8574 dengan differential update.
 *
 * Struktur kode:
 *  - pcf_write / lcd_write4 / lcd_send_byte : protokol 4-bit HD44780.
 *  - lcd_load_cgram()                       : 6 ikon status di CGRAM 0..5.
 *  - lcd_write_line()                       : differential update (anti-flicker).
 *  - mod_lcd_task()                         : baris 1 status + baris 2 rotasi 3 s.
 */

#include "mod_lcd.h"

#include <stdio.h>
#include <string.h>

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "app_config.h"
#include "mod_imu.h"
#include "mod_relay.h"
#include "raf_com.h"

static const char *TAG = "MOD_LCD";

/* Bit mapping PCF8574 -> HD44780 standar */
#define LCD_BIT_RS        0x01
#define LCD_BIT_EN        0x04
#define LCD_BIT_BACKLIGHT 0x08

/* Custom character slot (0..5) */
#define ICON_WIFI_ON   0x00
#define ICON_WIFI_OFF  0x01
#define ICON_MQTT_ON   0x02
#define ICON_RELAY_ON  0x03
#define ICON_RELAY_OFF 0x04
#define ICON_ALERT     0x05

static i2c_master_bus_handle_t s_bus = NULL;
static i2c_master_dev_handle_t s_dev = NULL;
static uint8_t                 s_addr = LCD_I2C_ADDR;

static char     s_prev_line0[17];
static char     s_prev_line1[17];
static uint32_t s_tick = 0;

static const uint8_t s_cgram_icons[6][8] = {
    /* 0: WiFi ON (signal bars) */
    { 0x00, 0x0E, 0x11, 0x04, 0x0A, 0x00, 0x04, 0x00 },
    /* 1: WiFi OFF (cross) */
    { 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x00, 0x00 },
    /* 2: MQTT ON (up-down arrow) */
    { 0x04, 0x0E, 0x1F, 0x04, 0x1F, 0x0E, 0x04, 0x00 },
    /* 3: Relay ON (filled block) */
    { 0x0E, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x0E, 0x00 },
    /* 4: Relay OFF (hollow box) */
    { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E, 0x00 },
    /* 5: Alert (!) */
    { 0x04, 0x0E, 0x0E, 0x0E, 0x04, 0x00, 0x04, 0x00 },
};

static esp_err_t pcf_write(uint8_t data)
{
    uint8_t b = (uint8_t)(data | LCD_BIT_BACKLIGHT);
    return i2c_master_transmit(s_dev, &b, 1, 50);
}

static void lcd_pulse_en(uint8_t data)
{
    (void)pcf_write((uint8_t)(data | LCD_BIT_EN));
    esp_rom_delay_us(1);
    (void)pcf_write((uint8_t)(data & ~LCD_BIT_EN));
    esp_rom_delay_us(45);
}

static void lcd_write4(uint8_t nibble, uint8_t mode)
{
    const uint8_t val = (uint8_t)((nibble & 0xF0) | mode);
    (void)pcf_write(val);
    lcd_pulse_en(val);
}

static void lcd_send_byte(uint8_t val, uint8_t mode)
{
    lcd_write4((uint8_t)(val & 0xF0), mode);
    lcd_write4((uint8_t)((val << 4) & 0xF0), mode);
}

static void lcd_cmd(uint8_t cmd)
{
    lcd_send_byte(cmd, 0);
}

static void lcd_data(uint8_t ch)
{
    lcd_send_byte(ch, LCD_BIT_RS);
}

static void lcd_set_cursor(uint8_t col, uint8_t row)
{
    static const uint8_t row_off[2] = { 0x00, 0x40 };
    lcd_cmd((uint8_t)(0x80 | (col + row_off[row & 0x01])));
}

static void lcd_load_cgram(void)
{
    for (uint8_t slot = 0; slot < 6; slot++) {
        lcd_cmd((uint8_t)(0x40 | (slot << 3)));
        for (uint8_t r = 0; r < 8; r++) {
            lcd_data(s_cgram_icons[slot][r]);
        }
    }
}

static void lcd_write_line(uint8_t row, const char *text, char *prev)
{
    char padded[17];
    memset(padded, ' ', 16);
    padded[16] = '\0';

    if (text != NULL) {
        size_t n = strlen(text);
        if (n > 16) n = 16;
        memcpy(padded, text, n);
    }

    if (memcmp(padded, prev, 16) == 0) {
        return;
    }

    lcd_set_cursor(0, row);
    for (int i = 0; i < 16; i++) {
        lcd_data((uint8_t)padded[i]);
    }
    memcpy(prev, padded, 17);
}

static void lcd_hw_init(void)
{
    vTaskDelay(pdMS_TO_TICKS(50));
    lcd_write4(0x30, 0);
    vTaskDelay(pdMS_TO_TICKS(5));
    lcd_write4(0x30, 0);
    esp_rom_delay_us(150);
    lcd_write4(0x30, 0);
    lcd_write4(0x20, 0); /* 4-bit mode */

    lcd_cmd(0x28);       /* 4-bit, 2 line, 5x8 */
    lcd_cmd(0x0C);       /* Display ON, cursor OFF */
    lcd_cmd(0x06);       /* Entry mode: increment */
    lcd_cmd(0x01);       /* Clear */
    vTaskDelay(pdMS_TO_TICKS(3));

    lcd_load_cgram();
    memset(s_prev_line0, 0, sizeof(s_prev_line0));
    memset(s_prev_line1, 0, sizeof(s_prev_line1));
}

esp_err_t mod_lcd_init(void)
{
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port          = I2C_NUM_0,
        .sda_io_num        = (gpio_num_t)PIN_LCD_SDA,
        .scl_io_num        = (gpio_num_t)PIN_LCD_SCL,
        .clk_source        = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };

    esp_err_t err = i2c_new_master_bus(&bus_cfg, &s_bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2c_new_master_bus gagal: %s", esp_err_to_name(err));
        return err;
    }

    s_addr = LCD_I2C_ADDR;
    err = i2c_master_probe(s_bus, s_addr, 100);
    if (err != ESP_OK) {
        const uint8_t alt = (s_addr == 0x27) ? 0x3F : 0x27;
        if (i2c_master_probe(s_bus, alt, 100) == ESP_OK) {
            s_addr = alt;
            err = ESP_OK;
        }
    }

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "LCD tidak terdeteksi di 0x27/0x3F (SDA=%d, SCL=%d)",
                 PIN_LCD_SDA, PIN_LCD_SCL);
        i2c_del_master_bus(s_bus);
        s_bus = NULL;
        return err;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = s_addr,
        .scl_speed_hz    = 100000,
    };

    err = i2c_master_bus_add_device(s_bus, &dev_cfg, &s_dev);
    if (err != ESP_OK) {
        i2c_del_master_bus(s_bus);
        s_bus = NULL;
        return err;
    }

    lcd_hw_init();
    lcd_write_line(0, " RAF FRAMEWORK  ", s_prev_line0);
    lcd_write_line(1, " Booting ESP32..", s_prev_line1);

    ESP_LOGI(TAG, "init OK (I2C0 SDA=%d SCL=%d addr=0x%02X)",
             PIN_LCD_SDA, PIN_LCD_SCL, s_addr);
    return ESP_OK;
}

static void fmt_signed_1d(char *out, float val)
{
    /* Format "+0.0" atau "-0.0" dalam 4 karakter tetap */
    if (val > 9.9f) val = 9.9f;
    if (val < -9.9f) val = -9.9f;
    snprintf(out, 5, "%+4.1f", val);
}

bool mod_lcd_is_healthy(void)
{
    return (s_dev != NULL);
}

void mod_lcd_task(void *arg)
{
    (void)arg;

    if (s_dev == NULL) {
        return;
    }

    s_tick++;

    const raf_com_status_t com = raf_com_get_status();
    const bool             rly = mod_relay_is_on();
    const mod_imu_data_t   imu = mod_imu_get_data();

    char line0[32];
    char line1[32];

    const char c_wifi = (char)(com.wifi_connected ? ICON_WIFI_ON : ICON_WIFI_OFF);
    const char c_mqtt = (char)(com.mqtt_connected ? ICON_MQTT_ON : ' ');
    const char c_rly  = (char)(rly ? ICON_RELAY_ON : ICON_RELAY_OFF);
    const unsigned long heap_kb = (unsigned long)((esp_get_free_heap_size() / 1024U) % 1000U);

    /* Baris 1: Status WiFi, MQTT, Relay ON/OFF, dan |a| atau shock alert */
    if (imu.valid && imu.alert && ((s_tick & 1U) == 0)) {
        snprintf(line0, sizeof(line0), "%c%c%c!SHOCK! %4.1fg",
                 c_wifi, c_mqtt, (char)ICON_ALERT, imu.mag_g);
    } else if (imu.valid) {
        snprintf(line0, sizeof(line0), "%c%c RLY:%c%-3s%4.1fg",
                 c_wifi, c_mqtt, c_rly, rly ? "ON" : "OFF", imu.mag_g);
    } else {
        snprintf(line0, sizeof(line0), "%c%c RLY:%c%-3s B:%02lu",
                 c_wifi, c_mqtt, c_rly, rly ? "ON" : "OFF",
                 (unsigned long)(com.buffer_count % 100));
    }

    /* Baris 2: Rotasi 3 halaman tiap 3 detik (6 x 500 ms) */
    const uint32_t page = (s_tick / 6U) % 3U;

    if (!imu.valid) {
        if (page == 0) {
            snprintf(line1, sizeof(line1), "IMU: N/A        ");
        } else if (page == 1) {
            snprintf(line1, sizeof(line1), "R:%-3s W:%s M:%s",
                     rly ? "ON" : "OFF",
                     com.wifi_connected ? "OK" : "--",
                     com.mqtt_connected ? "OK" : "--");
        } else {
            snprintf(line1, sizeof(line1), "UP:%02lu:%02lu H:%3luK",
                     (unsigned long)((com.uptime_s / 60U) % 100U),
                     (unsigned long)(com.uptime_s % 60U),
                     heap_kb);
        }
    } else if (page == 0) {
        /* Semua 3 sumbu X, Y, Z sekaligus: "X+0.0Y-0.0Z+1.0 " (16 char) */
        char sx[5], sy[5], sz[5];
        fmt_signed_1d(sx, imu.ax);
        fmt_signed_1d(sy, imu.ay);
        fmt_signed_1d(sz, imu.az);
        snprintf(line1, sizeof(line1), "X%sY%sZ%s ", sx, sy, sz);
    } else if (page == 1) {
        /* Presisi 2 desimal untuk X dan Y */
        snprintf(line1, sizeof(line1), "X:%+5.2f Y:%+5.2f ", imu.ax, imu.ay);
    } else {
        /* Presisi 2 desimal untuk Z + Free Heap */
        snprintf(line1, sizeof(line1), "Z:%+5.2f H:%3luKB",
                 imu.az, heap_kb);
    }

    lcd_write_line(0, line0, s_prev_line0);
    lcd_write_line(1, line1, s_prev_line1);
}
