/*
 * raf_mod_imu.c
 *
 *  RAF Modules - Generic MPU6050 IMU Implementation
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#include "raf_mod_imu.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "raf_com.h"
#include "raf_utils.h"

static const char *TAG = "RAF_MOD_IMU";

#define MPU_REG_PWR_MGMT_1   0x6B
#define MPU_REG_ACCEL_CONFIG 0x1C
#define MPU_REG_ACCEL_XOUT_H 0x3B
#define MPU_REG_WHO_AM_I     0x75
#define MPU_ACCEL_SCALE_4G   8192.0f

static raf_mod_imu_cfg_t       s_cfg;
static bool                    s_configured = false;
static i2c_master_bus_handle_t s_bus = NULL;
static i2c_master_dev_handle_t s_dev = NULL;
static SemaphoreHandle_t       s_lock = NULL;

static raf_kalman1d_t s_kf_x;
static raf_kalman1d_t s_kf_y;
static raf_kalman1d_t s_kf_z;

static raf_mod_imu_data_t s_data;
static uint32_t           s_pub_div = 0;
static bool               s_prev_alert = false;
static uint32_t           s_consec_err = 0;

static esp_err_t mpu_write_reg(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = { reg, val };
    return i2c_master_transmit(s_dev, buf, sizeof(buf), 50);
}

static esp_err_t mpu_read_regs(uint8_t reg, uint8_t *out, size_t len)
{
    return i2c_master_transmit_receive(s_dev, &reg, 1, out, len, 50);
}

esp_err_t raf_mod_imu_configure(const raf_mod_imu_cfg_t *cfg)
{
    if (cfg == NULL || cfg->topic_imu == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    s_cfg = *cfg;
    s_configured = true;
    return ESP_OK;
}

esp_err_t raf_mod_imu_init(void)
{
    if (!s_configured) {
        return ESP_ERR_INVALID_STATE;
    }

    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }
    memset(&s_data, 0, sizeof(s_data));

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

    err = i2c_master_probe(s_bus, s_cfg.i2c_addr, 100);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "MPU6050 tidak terdeteksi di 0x%02X (SDA=%d, SCL=%d)",
                 s_cfg.i2c_addr, s_cfg.sda_pin, s_cfg.scl_pin);
        i2c_del_master_bus(s_bus);
        s_bus = NULL;
        return err;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = s_cfg.i2c_addr,
        .scl_speed_hz    = 100000,
    };

    err = i2c_master_bus_add_device(s_bus, &dev_cfg, &s_dev);
    if (err != ESP_OK) {
        i2c_del_master_bus(s_bus);
        s_bus = NULL;
        return err;
    }

    err = mpu_write_reg(MPU_REG_PWR_MGMT_1, 0x00);
    if (err == ESP_OK) {
        err = mpu_write_reg(MPU_REG_ACCEL_CONFIG, 0x08); /* +-4g */
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "konfigurasi MPU6050 gagal: %s", esp_err_to_name(err));
        return err;
    }

    uint8_t who = 0;
    (void)mpu_read_regs(MPU_REG_WHO_AM_I, &who, 1);

    raf_kalman1d_init(&s_kf_x, 0.02f, 0.15f, 0.0f);
    raf_kalman1d_init(&s_kf_y, 0.02f, 0.15f, 0.0f);
    raf_kalman1d_init(&s_kf_z, 0.02f, 0.15f, 1.0f);

    ESP_LOGI(TAG, "init OK (I2C%d SDA=%d SCL=%d addr=0x%02X WHO=0x%02X)",
             s_cfg.i2c_port, s_cfg.sda_pin, s_cfg.scl_pin, s_cfg.i2c_addr, who);
    return ESP_OK;
}

void raf_mod_imu_task(void *arg)
{
    (void)arg;

    if (s_dev == NULL) {
        return;
    }

    uint8_t raw[6];
    esp_err_t err = mpu_read_regs(MPU_REG_ACCEL_XOUT_H, raw, sizeof(raw));
    if (err != ESP_OK) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_data.err_count++;
        s_consec_err++;
        if (s_data.err_count <= 3 || (s_data.err_count % 50) == 0) {
            ESP_LOGW(TAG, "baca IMU gagal (%lu): %s",
                     (unsigned long)s_data.err_count, esp_err_to_name(err));
        }
        xSemaphoreGive(s_lock);
        return;
    }

    s_consec_err = 0;

    const int16_t rx = (int16_t)((raw[0] << 8) | raw[1]);
    const int16_t ry = (int16_t)((raw[2] << 8) | raw[3]);
    const int16_t rz = (int16_t)((raw[4] << 8) | raw[5]);

    const float ax = raf_kalman1d_update(&s_kf_x, (float)rx / MPU_ACCEL_SCALE_4G);
    const float ay = raf_kalman1d_update(&s_kf_y, (float)ry / MPU_ACCEL_SCALE_4G);
    const float az = raf_kalman1d_update(&s_kf_z, (float)rz / MPU_ACCEL_SCALE_4G);
    const float mag = sqrtf((ax * ax) + (ay * ay) + (az * az));
    const bool  alert = (mag > s_cfg.alert_g);

    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_data.valid = true;
    s_data.ax = ax;
    s_data.ay = ay;
    s_data.az = az;
    s_data.mag_g = mag;
    s_data.alert = alert;
    s_data.sample_count++;
    xSemaphoreGive(s_lock);

    s_pub_div++;
    const bool trigger_alert = (alert && !s_prev_alert);
    s_prev_alert = alert;

    if ((s_pub_div >= 10 || trigger_alert) &&
        raf_com_get_state() == RAF_COM_STATE_RUNNING) {
        s_pub_div = 0;

        char payload[160];
        snprintf(payload, sizeof(payload),
                 "{\"ax\":%.2f,\"ay\":%.2f,\"az\":%.2f,"
                 "\"mag\":%.2f,\"alert\":%s}",
                 ax, ay, az, mag, alert ? "true" : "false");
        (void)raf_com_publish(s_cfg.topic_imu, payload, 0);
    }
}

bool raf_mod_imu_is_healthy(void)
{
    return (s_dev != NULL) && (s_consec_err < 10U);
}

raf_mod_imu_data_t raf_mod_imu_get_data(void)
{
    raf_mod_imu_data_t copy;
    memset(&copy, 0, sizeof(copy));

    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        copy = s_data;
        xSemaphoreGive(s_lock);
    }
    return copy;
}
