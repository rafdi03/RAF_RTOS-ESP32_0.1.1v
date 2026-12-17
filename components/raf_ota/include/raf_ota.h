/*
 * raf_ota.h
 *
 *  RAF OTA - Non-Blocking OTA Firmware Update Service (Layer 3)
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#ifndef RAF_OTA_H_
#define RAF_OTA_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    RAF_OTA_IDLE = 0,
    RAF_OTA_IN_PROGRESS,
    RAF_OTA_SUCCESS,
    RAF_OTA_FAILED,
} raf_ota_state_t;

typedef struct {
    const char *default_url;
    const char *cert_pem;
    uint32_t    timeout_ms;
    bool        auto_reboot;
    bool        auto_confirm_on_boot;
} raf_ota_cfg_t;

typedef struct {
    bool            initialized;
    raf_ota_state_t state;
    esp_err_t       last_err;
    char            running_partition[16];
} raf_ota_status_t;

esp_err_t        raf_ota_init(const raf_ota_cfg_t *cfg);
esp_err_t        raf_ota_deinit(void);
esp_err_t        raf_ota_start(const char *url_override);
raf_ota_status_t raf_ota_get_status(void);
const char      *raf_ota_state_name(raf_ota_state_t st);
bool             raf_ota_is_busy(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_OTA_H_ */
