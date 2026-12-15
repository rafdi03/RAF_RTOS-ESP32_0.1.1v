/*
 * raf_mod_imu.h
 *
 *  RAF Modules - Generic MPU6050 IMU (I2C Master + Kalman 1D)
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#ifndef RAF_MOD_IMU_H_
#define RAF_MOD_IMU_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int         i2c_port;
    int         sda_pin;
    int         scl_pin;
    uint8_t     i2c_addr;
    float       alert_g;
    const char *topic_imu;
} raf_mod_imu_cfg_t;

typedef struct {
    bool     valid;
    float    ax;
    float    ay;
    float    az;
    float    mag_g;
    bool     alert;
    uint32_t sample_count;
    uint32_t err_count;
} raf_mod_imu_data_t;

esp_err_t          raf_mod_imu_configure(const raf_mod_imu_cfg_t *cfg);
esp_err_t          raf_mod_imu_init(void);
void               raf_mod_imu_task(void *arg);
bool               raf_mod_imu_is_healthy(void);
raf_mod_imu_data_t raf_mod_imu_get_data(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_MOD_IMU_H_ */
