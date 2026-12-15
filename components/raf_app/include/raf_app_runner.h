/*
 * raf_app_runner.h
 *
 *  RAF App - Application Orchestration API
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#ifndef RAF_APP_RUNNER_H_
#define RAF_APP_RUNNER_H_

#include <stdint.h>

#include "esp_err.h"

#include "raf_com.h"
#include "raf_modules.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    raf_com_cfg_t       com;
#if RAF_HAS_MOD_RELAY
    raf_mod_relay_cfg_t relay;
#endif
#if RAF_HAS_MOD_IMU
    raf_mod_imu_cfg_t   imu;
#endif
#if RAF_HAS_MOD_LCD
    raf_mod_lcd_cfg_t   lcd;
#endif
} raf_app_cfg_t;

/**
 * @brief Jalankan seluruh urutan boot framework, modul, dan task aplikasi.
 *
 * STABILITY: EXTENDED (v1.x).
 */
esp_err_t raf_app_boot(const raf_app_cfg_t *cfg);

#ifdef __cplusplus
}
#endif

#endif /* RAF_APP_RUNNER_H_ */
