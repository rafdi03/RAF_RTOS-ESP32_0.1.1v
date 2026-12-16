/*
 * raf_app_runner.h
 *
 *  RAF App - Application & Domain Logic Layer API (Layer 4)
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

typedef enum {
    RAF_APP_STATE_BOOT = 0,
    RAF_APP_STATE_NORMAL,
    RAF_APP_STATE_ALARM,
    RAF_APP_STATE_DEGRADED,
} raf_app_state_t;

typedef struct {
    raf_com_cfg_t       com;
#if RAF_HAS_MOD_RELAY
    raf_relay_cfg_t     relay;
    const char         *topic_relay_state;
    const char         *topic_relay_cmd;
#endif
#if RAF_HAS_MOD_IMU
    raf_imu_cfg_t       imu;
    float               imu_alert_g;
    const char         *topic_imu;
#endif
#if RAF_HAS_MOD_LCD
    raf_lcd_cfg_t       lcd;
#endif
} raf_app_cfg_t;

/**
 * @brief Jalankan seluruh urutan boot framework, modul, dan task aplikasi.
 *
 * STABILITY: EXTENDED (v1.x).
 */
esp_err_t raf_app_boot(const raf_app_cfg_t *cfg);

/**
 * @brief Ambil pointer read-only konfigurasi aplikasi aktif.
 */
const raf_app_cfg_t *raf_app_get_config(void);

/**
 * @brief Cetak ringkasan konfigurasi aktif (Com, WiFi, MQTT, UART, CAN, Health).
 */
void raf_app_print_config(void);

/**
 * @brief Ambil state mesin aplikasi saat ini (BOOT, NORMAL, ALARM, DEGRADED).
 */
raf_app_state_t raf_app_get_state(void);

/**
 * @brief Konversi state aplikasi menjadi string yang mudah dibaca.
 */
const char *raf_app_state_name(raf_app_state_t st);

#ifdef __cplusplus
}
#endif

#endif /* RAF_APP_RUNNER_H_ */
