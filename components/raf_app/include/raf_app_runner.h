/*
 * raf_app_runner.h
 *
 *  RAF App - Generic Framework Application Engine API (Layer 4 Core)
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 *
 *  Generic: tidak bergantung pada driver hardware contoh (relay/imu/lcd).
 *  User cukup mendaftarkan tabel modulnya melalui raf_app_cfg_t.
 */

#ifndef RAF_APP_RUNNER_H_
#define RAF_APP_RUNNER_H_

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include "raf_com.h"
#include "raf_core.h"

#ifdef __cplusplus
extern "C" {
#endif

struct raf_module_s;

typedef enum {
    RAF_APP_STATE_BOOT = 0,
    RAF_APP_STATE_NORMAL,
    RAF_APP_STATE_ALARM,
    RAF_APP_STATE_DEGRADED,
} raf_app_state_t;

typedef struct {
    raf_com_cfg_t              com;
    const struct raf_module_s *modules;
    size_t                     module_count;
    raf_com_link_rx_cb_t       link_rx_cb;
    void                      *link_rx_ctx;
} raf_app_cfg_t;

/**
 * @brief Jalankan seluruh urutan boot framework, modul user, dan task.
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
 * @brief Atur state mesin aplikasi (BOOT, NORMAL, ALARM, DEGRADED).
 */
void raf_app_set_state(raf_app_state_t st);

/**
 * @brief Ambil state mesin aplikasi saat ini.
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
