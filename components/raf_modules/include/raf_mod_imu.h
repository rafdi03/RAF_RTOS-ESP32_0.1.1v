/*
 * raf_mod_imu.h
 *
 *  RAF Modules - Generic MPU6050 IMU Device Driver (Handle-Based, Layer 2)
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#ifndef RAF_MOD_IMU_H_
#define RAF_MOD_IMU_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "raf_hal_i2c.h"
#include "raf_kalman.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int     i2c_port;
    int     sda_pin;
    int     scl_pin;
    uint8_t i2c_addr;
} raf_imu_cfg_t;

typedef struct {
    bool     valid;
    float    ax;
    float    ay;
    float    az;
    float    mag_g;
    uint32_t sample_count;
    uint32_t err_count;
} raf_imu_sample_t;

typedef struct {
    raf_imu_cfg_t     cfg;
    bool              configured;
    raf_hal_i2c_dev_t i2c_dev;
    raf_kalman1d_t    kf_x;
    raf_kalman1d_t    kf_y;
    raf_kalman1d_t    kf_z;
    raf_imu_sample_t  last;
    uint32_t          consec_err;
    void             *lock;
} raf_imu_t;

esp_err_t        raf_imu_configure(raf_imu_t *dev, const raf_imu_cfg_t *cfg);
esp_err_t        raf_imu_init(raf_imu_t *dev);
esp_err_t        raf_imu_deinit(raf_imu_t *dev);
esp_err_t        raf_imu_read(raf_imu_t *dev, raf_imu_sample_t *out);
raf_imu_sample_t raf_imu_get_last(const raf_imu_t *dev);
bool             raf_imu_is_healthy(const raf_imu_t *dev);

#ifdef __cplusplus
}
#endif

#endif /* RAF_MOD_IMU_H_ */
