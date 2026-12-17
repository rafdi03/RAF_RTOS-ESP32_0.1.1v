/*
 * user_app.h
 *
 *  RAF User Application Entry Point (User Zone)
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 *
 *  This file resides in main/ (User Zone).
 *  You do NOT need to edit components/ to create a new project.
 */

#ifndef MAIN_USER_APP_H_
#define MAIN_USER_APP_H_

#include "esp_err.h"
#include "raf_com_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Configure user project modules and start the RAF framework.
 */
esp_err_t user_app_start(const raf_com_cfg_t *com_cfg);

#ifdef __cplusplus
}
#endif

#endif /* MAIN_USER_APP_H_ */
