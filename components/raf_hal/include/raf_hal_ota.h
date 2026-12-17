/*
 * raf_hal_ota.h
 *
 *  RAF HAL - OTA Firmware Update and Rollback Abstraction
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#ifndef RAF_HAL_OTA_H_
#define RAF_HAL_OTA_H_

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t raf_hal_ota_confirm_running_app(void);
esp_err_t raf_hal_ota_perform(const char *url,
                              const char *cert_pem,
                              uint32_t timeout_ms);
void      raf_hal_ota_get_running_partition(char *out_label, size_t max_len);

#ifdef __cplusplus
}
#endif

#endif /* RAF_HAL_OTA_H_ */
