/*
 * SPDX-FileCopyrightText: 2026 @rafdi
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file   mod_imu.h
 * @author @rafdi
 * @brief  Modul sensor akselerometer MPU6050 (I2C_NUM_1, addr 0x68).
 *
 * Struktur modul:
 *  - mod_imu_init()       : inisialisasi I2C master bus 1, probe, wake-up +-4g.
 *  - mod_imu_task()       : baca 3-sumbu, filter Kalman 1D, deteksi shock.
 *  - mod_imu_get_data()   : snapshot thread-safe untuk LCD, UART, dan MQTT.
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
