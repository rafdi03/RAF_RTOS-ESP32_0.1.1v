/*
 * raf_hal_storage.h
 *
 *  RAF HAL - Modular Storage Abstraction (Flash SPIFFS / MicroSD SPI)
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#ifndef RAF_HAL_STORAGE_H_
#define RAF_HAL_STORAGE_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    RAF_STORAGE_FLASH  = 0,
    RAF_STORAGE_SD_SPI = 1,
    RAF_STORAGE_AUTO   = 2,
} raf_hal_storage_backend_t;

typedef struct {
    raf_hal_storage_backend_t backend;
    const char               *partition_label; /* default "storage" untuk Flash */
    int                       sd_mosi_pin;
    int                       sd_miso_pin;
    int                       sd_sclk_pin;
    int                       sd_cs_pin;
    uint32_t                  sd_max_freq_khz; /* default 10000 kHz */
} raf_hal_storage_cfg_t;

esp_err_t raf_hal_storage_mount(const raf_hal_storage_cfg_t *cfg,
                                const char **out_base_path,
                                raf_hal_storage_backend_t *out_active_backend);
esp_err_t raf_hal_storage_unmount(void);
bool      raf_hal_storage_is_mounted(void);
raf_hal_storage_backend_t raf_hal_storage_get_backend(void);
const char *raf_hal_storage_backend_name(raf_hal_storage_backend_t b);
esp_err_t raf_hal_storage_get_space(uint64_t *total_bytes, uint64_t *used_bytes);

#ifdef __cplusplus
}
#endif

#endif /* RAF_HAL_STORAGE_H_ */
