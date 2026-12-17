/*
 * raf_mod_imu.c
 *
 *  RAF Modules - Generic MPU6050 IMU Device Driver Implementation (Layer 2)
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#include "raf_mod_imu.h"

#include <math.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "RAF_MOD_IMU";

#define MPU_REG_PWR_MGMT_1   0x6B
#define MPU_REG_ACCEL_CONFIG 0x1C
#define MPU_REG_ACCEL_XOUT_H 0x3B
#define MPU_REG_WHO_AM_I     0x75
#define MPU_ACCEL_SCALE_4G   8192.0f

static esp_err_t mpu_write_reg(raf_hal_i2c_dev_t i2c_dev,
                               uint8_t reg, uint8_t val)
{
    const uint8_t buf[2] = { reg, val };
    return raf_hal_i2c_write(i2c_dev, buf, sizeof(buf), 50);
}

static esp_err_t mpu_read_regs(raf_hal_i2c_dev_t i2c_dev,
                               uint8_t reg, uint8_t *out, size_t len)
{
    return raf_hal_i2c_write_read(i2c_dev, &reg, 1, out, len, 50);
}

esp_err_t raf_imu_configure(raf_imu_t *dev, const raf_imu_cfg_t *cfg)
{
    if (dev == NULL || cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(dev, 0, sizeof(*dev));
    dev->cfg = *cfg;
    dev->configured = true;
    return ESP_OK;
}

esp_err_t raf_imu_init(raf_imu_t *dev)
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

    SemaphoreHandle_t mtx = xSemaphoreCreateMutex();
    if (mtx == NULL) {
        return ESP_ERR_NO_MEM;
    }
    dev->lock = (void *)mtx;

    const raf_hal_i2c_cfg_t icfg = {
        .port    = dev->cfg.i2c_port,
        .sda_pin = dev->cfg.sda_pin,
        .scl_pin = dev->cfg.scl_pin,
        .addr    = dev->cfg.i2c_addr,
        .clk_hz  = 100000U,
    };

    esp_err_t err = raf_hal_i2c_dev_init(&icfg, &dev->i2c_dev);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "MPU6050 not detected at 0x%02X (SDA=%d, SCL=%d)",
                 dev->cfg.i2c_addr, dev->cfg.sda_pin, dev->cfg.scl_pin);
        vSemaphoreDelete(mtx);
        dev->lock = NULL;
        return err;
    }

    err = mpu_write_reg(dev->i2c_dev, MPU_REG_PWR_MGMT_1, 0x00);
    if (err == ESP_OK) {
        err = mpu_write_reg(dev->i2c_dev, MPU_REG_ACCEL_CONFIG, 0x08);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "MPU6050 configuration failed: %s", esp_err_to_name(err));
        (void)raf_hal_i2c_dev_deinit(dev->i2c_dev);
        dev->i2c_dev = NULL;
        vSemaphoreDelete(mtx);
        dev->lock = NULL;
        return err;
    }

    uint8_t who = 0;
    (void)mpu_read_regs(dev->i2c_dev, MPU_REG_WHO_AM_I, &who, 1);

    raf_kalman1d_init(&dev->kf_x, 0.02f, 0.15f, 0.0f);
    raf_kalman1d_init(&dev->kf_y, 0.02f, 0.15f, 0.0f);
    raf_kalman1d_init(&dev->kf_z, 0.02f, 0.15f, 1.0f);

    ESP_LOGI(TAG, "init OK (I2C%d SDA=%d SCL=%d addr=0x%02X WHO=0x%02X)",
             dev->cfg.i2c_port, dev->cfg.sda_pin, dev->cfg.scl_pin,
             dev->cfg.i2c_addr, who);
    return ESP_OK;
}

esp_err_t raf_imu_deinit(raf_imu_t *dev)
{
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (dev->i2c_dev != NULL) {
        (void)raf_hal_i2c_dev_deinit(dev->i2c_dev);
        dev->i2c_dev = NULL;
    }
    if (dev->lock != NULL) {
        vSemaphoreDelete((SemaphoreHandle_t)dev->lock);
        dev->lock = NULL;
    }
    return ESP_OK;
}

esp_err_t raf_imu_read(raf_imu_t *dev, raf_imu_sample_t *out)
{
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (dev->i2c_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t raw[6];
    esp_err_t err = mpu_read_regs(dev->i2c_dev, MPU_REG_ACCEL_XOUT_H,
                                  raw, sizeof(raw));
    SemaphoreHandle_t mtx = (SemaphoreHandle_t)dev->lock;

    if (err != ESP_OK) {
        if (mtx != NULL) {
            xSemaphoreTake(mtx, portMAX_DELAY);
        }
        dev->last.err_count++;
        dev->consec_err++;
        const uint32_t ec = dev->last.err_count;
        if (mtx != NULL) {
            xSemaphoreGive(mtx);
        }
        if (ec <= 3 || (ec % 50) == 0) {
            ESP_LOGW(TAG, "IMU read failed (%lu): %s",
                     (unsigned long)ec, esp_err_to_name(err));
        }
        return err;
    }

    const int16_t rx = (int16_t)((raw[0] << 8) | raw[1]);
    const int16_t ry = (int16_t)((raw[2] << 8) | raw[3]);
    const int16_t rz = (int16_t)((raw[4] << 8) | raw[5]);

    const float ax = raf_kalman1d_update(&dev->kf_x,
                                         (float)rx / MPU_ACCEL_SCALE_4G);
    const float ay = raf_kalman1d_update(&dev->kf_y,
                                         (float)ry / MPU_ACCEL_SCALE_4G);
    const float az = raf_kalman1d_update(&dev->kf_z,
                                         (float)rz / MPU_ACCEL_SCALE_4G);
    const float mag = sqrtf((ax * ax) + (ay * ay) + (az * az));

    if (mtx != NULL) {
        xSemaphoreTake(mtx, portMAX_DELAY);
    }
    dev->consec_err = 0;
    dev->last.valid = true;
    dev->last.ax = ax;
    dev->last.ay = ay;
    dev->last.az = az;
    dev->last.mag_g = mag;
    dev->last.sample_count++;
    const raf_imu_sample_t snap = dev->last;
    if (mtx != NULL) {
        xSemaphoreGive(mtx);
    }

    if (out != NULL) {
        *out = snap;
    }
    return ESP_OK;
}

raf_imu_sample_t raf_imu_get_last(const raf_imu_t *dev)
{
    raf_imu_sample_t copy;
    memset(&copy, 0, sizeof(copy));
    if (dev == NULL) {
        return copy;
    }

    SemaphoreHandle_t mtx = (SemaphoreHandle_t)dev->lock;
    if (mtx != NULL) {
        xSemaphoreTake(mtx, portMAX_DELAY);
    }
    copy = dev->last;
    if (mtx != NULL) {
        xSemaphoreGive(mtx);
    }
    return copy;
}

bool raf_imu_is_healthy(const raf_imu_t *dev)
{
    return (dev != NULL) && (dev->i2c_dev != NULL) && (dev->consec_err < 10U);
}
