/*
 * mod_imu.h
 *
 *  Fase 4 - Modul IMU MPU6050 (I2C_NUM_1, SDA=14, SCL=27, addr=0x68)
 */

#ifndef MAIN_MOD_IMU_H_
#define MAIN_MOD_IMU_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool     valid;
    float    ax;
    float    ay;
    float    az;
    float    mag_g;
    bool     alert;
    uint32_t sample_count;
    uint32_t err_count;
} mod_imu_data_t;

esp_err_t      mod_imu_init(void);
void           mod_imu_task(void *arg);
bool           mod_imu_is_healthy(void);
mod_imu_data_t mod_imu_get_data(void);

#ifdef __cplusplus
}
#endif

#endif /* MAIN_MOD_IMU_H_ */
