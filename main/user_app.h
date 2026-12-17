/*
 * user_app.h
 *
 *  RAF User Application Entry Point (Zona User)
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 *
 *  File ini berada di folder main/ (Zona User).
 *  Anda TIDAK perlu mengedit folder components/ untuk membuat proyek baru.
 */

#ifndef MAIN_USER_APP_H_
#define MAIN_USER_APP_H_

#include "esp_err.h"
#include "raf_com_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Konfigurasi modul proyek user dan jalankan framework RAF.
 */
esp_err_t user_app_start(const raf_com_cfg_t *com_cfg);

#ifdef __cplusplus
}
#endif

#endif /* MAIN_USER_APP_H_ */
