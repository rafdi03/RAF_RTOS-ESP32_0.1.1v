/*
 * raf_mod_lcd.c
 *
 *  RAF Modules - Generic HD44780 16x2 LCD Implementation
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#include "raf_mod_lcd.h"

#include <stdio.h>
#include <string.h>

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "RAF_MOD_LCD";

#define LCD_BIT_RS        0x01
#define LCD_BIT_EN        0x04
#define LCD_BIT_BACKLIGHT 0x08

#define ICON_WIFI_ON   0x01
#define ICON_WIFI_OFF  0x02
#define ICON_MQTT_ON   0x03
#define ICON_RELAY_ON  0x04
#define ICON_RELAY_OFF 0x05
#define ICON_ALERT     0x06

static raf_mod_lcd_cfg_t       s_cfg;
static bool                    s_configured = false;
static raf_mod_lcd_view_fn_t   s_view_fn = NULL;
static void                   *s_view_ctx = NULL;
static i2c_master_bus_handle_t s_bus = NULL;
static i2c_master_dev_handle_t s_dev = NULL;
static uint8_t                 s_addr = 0x27;

static char     s_prev_line0[17];
static char     s_prev_line1[17];
static uint32_t s_tick = 0;

static const uint8_t s_cgram_icons[6][8] = {
    { 0x00, 0x0E, 0x11, 0x04, 0x0A, 0x00, 0x04, 0x00 }, /* WiFi ON */
    { 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x00, 0x00 }, /* WiFi OFF */
    { 0x04, 0x0E, 0x1F, 0x04, 0x1F, 0x0E, 0x04, 0x00 }, /* MQTT ON */
    { 0x0E, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x0E, 0x00 }, /* Relay ON */
    { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E, 0x00 }, /* Relay OFF */
    { 0x04, 0x0E, 0x0E, 0x0E, 0x04, 0x00, 0x04, 0x00 }, /* Alert */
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
    /* Slot 1..6 agar 0x00 (NUL) tidak memotong string snprintf */
    for (uint8_t i = 0; i < 6; i++) {
        const uint8_t slot = (uint8_t)(i + 1);
        lcd_cmd((uint8_t)(0x40 | (slot << 3)));
        for (uint8_t r = 0; r < 8; r++) {
            lcd_data(s_cgram_icons[i][r]);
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
    /* Gunakan esp_rom_delay_us karena CONFIG_FREERTOS_HZ=100 (1 tick=10 ms)
     * membuat pdMS_TO_TICKS(3..5) bernilai 0 tick. */
    vTaskDelay(pdMS_TO_TICKS(60));
    lcd_write4(0x30, 0);
    esp_rom_delay_us(5000);
    lcd_write4(0x30, 0);
    esp_rom_delay_us(200);
    lcd_write4(0x30, 0);
    esp_rom_delay_us(200);
    lcd_write4(0x20, 0);
    esp_rom_delay_us(200);

    lcd_cmd(0x28);
    lcd_cmd(0x0C);
    lcd_cmd(0x06);
    lcd_cmd(0x01);
    esp_rom_delay_us(2500);

    lcd_load_cgram();
    memset(s_prev_line0, 0, sizeof(s_prev_line0));
    memset(s_prev_line1, 0, sizeof(s_prev_line1));
}

esp_err_t raf_mod_lcd_configure(const raf_mod_lcd_cfg_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    s_cfg = *cfg;
    s_configured = true;
    return ESP_OK;
}

esp_err_t raf_mod_lcd_set_view_fn(raf_mod_lcd_view_fn_t fn, void *ctx)
{
    s_view_fn = fn;
    s_view_ctx = ctx;
    return ESP_OK;
}

esp_err_t raf_mod_lcd_init(void)
{
    if (!s_configured) {
        return ESP_ERR_INVALID_STATE;
    }

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port          = (i2c_port_num_t)s_cfg.i2c_port,
        .sda_io_num        = (gpio_num_t)s_cfg.sda_pin,
        .scl_io_num        = (gpio_num_t)s_cfg.scl_pin,
        .clk_source        = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };

    esp_err_t err = i2c_new_master_bus(&bus_cfg, &s_bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2c_new_master_bus gagal: %s", esp_err_to_name(err));
        return err;
    }

    s_addr = s_cfg.i2c_addr;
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
                 s_cfg.sda_pin, s_cfg.scl_pin);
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

    ESP_LOGI(TAG, "init OK (I2C%d SDA=%d SCL=%d addr=0x%02X)",
             s_cfg.i2c_port, s_cfg.sda_pin, s_cfg.scl_pin, s_addr);
    return ESP_OK;
}

static void fmt_signed_1d(char *out, float val)
{
    if (val > 9.9f) val = 9.9f;
    if (val < -9.9f) val = -9.9f;
    snprintf(out, 5, "%+4.1f", val);
}

bool raf_mod_lcd_is_healthy(void)
{
    return (s_dev != NULL);
}

void raf_mod_lcd_task(void *arg)
{
    (void)arg;

    if (s_dev == NULL) {
        return;
    }

    s_tick++;

    raf_mod_lcd_view_t v;
    memset(&v, 0, sizeof(v));
    if (s_view_fn != NULL) {
        s_view_fn(&v, s_view_ctx);
    }

    char line0[32];
    char line1[32];

    const char c_wifi = (char)(v.wifi_connected ? ICON_WIFI_ON : ICON_WIFI_OFF);
    const char c_mqtt = (char)(v.mqtt_connected ? ICON_MQTT_ON : ' ');
    const unsigned long heap_kb =
        (unsigned long)((esp_get_free_heap_size() / 1024U) % 1000U);

    if (v.imu_valid && v.imu_alert && ((s_tick & 1U) == 0)) {
        snprintf(line0, sizeof(line0), "%c%c%c!SHOCK! %4.1fg",
                 c_wifi, c_mqtt, (char)ICON_ALERT, v.mag_g);
    } else if (v.has_relay && v.imu_valid) {
        snprintf(line0, sizeof(line0), "%c%c RLY:%-3s %4.1fg",
                 c_wifi, c_mqtt, v.relay_on ? "ON" : "OFF", v.mag_g);
    } else if (v.has_relay) {
        snprintf(line0, sizeof(line0), "%c%c RLY:%-3s  B:%02lu",
                 c_wifi, c_mqtt, v.relay_on ? "ON" : "OFF",
                 (unsigned long)(v.buffer_count % 100));
    } else if (v.imu_valid) {
        snprintf(line0, sizeof(line0), "%c%c IMU    %4.1fg",
                 c_wifi, c_mqtt, v.mag_g);
    } else {
        snprintf(line0, sizeof(line0), "%c%c RAF READY    ", c_wifi, c_mqtt);
    }

    const uint32_t page = (s_tick / 6U) % 3U;

    if (!v.imu_valid) {
        if (page == 0 && v.has_relay) {
            snprintf(line1, sizeof(line1), "R:%-3s W:%s M:%s",
                     v.relay_on ? "ON" : "OFF",
                     v.wifi_connected ? "OK" : "--",
                     v.mqtt_connected ? "OK" : "--");
        } else if (page == 1) {
            snprintf(line1, sizeof(line1), "W:%s M:%s B:%02lu   ",
                     v.wifi_connected ? "OK" : "--",
                     v.mqtt_connected ? "OK" : "--",
                     (unsigned long)(v.buffer_count % 100));
        } else {
            snprintf(line1, sizeof(line1), "UP:%02lu:%02lu H:%3luK",
                     (unsigned long)((v.uptime_s / 60U) % 100U),
                     (unsigned long)(v.uptime_s % 60U),
                     heap_kb);
        }
    } else if (page == 0) {
        char sx[5], sy[5], sz[5];
        fmt_signed_1d(sx, v.ax);
        fmt_signed_1d(sy, v.ay);
        fmt_signed_1d(sz, v.az);
        snprintf(line1, sizeof(line1), "X%sY%sZ%s ", sx, sy, sz);
    } else if (page == 1) {
        snprintf(line1, sizeof(line1), "X:%+5.2f Y:%+5.2f ", v.ax, v.ay);
    } else {
        snprintf(line1, sizeof(line1), "Z:%+5.2f H:%3luKB",
                 v.az, heap_kb);
    }

    lcd_write_line(0, line0, s_prev_line0);
    lcd_write_line(1, line1, s_prev_line1);
}
