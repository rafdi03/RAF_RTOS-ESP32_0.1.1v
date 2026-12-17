/*
 * raf_hal_storage.c
 *
 *  RAF HAL - Modular Storage Abstraction (Flash SPIFFS / MicroSD SPI)
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#include "raf_hal_storage.h"

#include <string.h>

#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_log.h"
#include "esp_spiffs.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"

static const char *TAG = "RAF_HAL_STOR";

#define FLASH_BASE_PATH "/storage"
#define SD_BASE_PATH    "/sdcard"

static bool                      s_mounted = false;
static raf_hal_storage_backend_t s_active_backend = RAF_STORAGE_FLASH;
static char                      s_part_label[24] = "storage";
static sdmmc_card_t             *s_sd_card = NULL;
static spi_host_device_t         s_sd_host = SDSPI_DEFAULT_HOST;
static bool                      s_spi_bus_init = false;

static esp_err_t mount_flash(const raf_hal_storage_cfg_t *cfg)
{
    const char *label = (cfg != NULL && cfg->partition_label != NULL &&
                         cfg->partition_label[0] != '\0')
                            ? cfg->partition_label
                            : "storage";

    strncpy(s_part_label, label, sizeof(s_part_label) - 1);
    s_part_label[sizeof(s_part_label) - 1] = '\0';

    const esp_vfs_spiffs_conf_t conf = {
        .base_path              = FLASH_BASE_PATH,
        .partition_label        = s_part_label,
        .max_files              = 4,
        .format_if_mount_failed = true,
    };

    esp_err_t err = esp_vfs_spiffs_register(&conf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SPIFFS registration failed (%s): %s",
                 s_part_label, esp_err_to_name(err));
        return err;
    }

    size_t total = 0;
    size_t used = 0;
    if (esp_spiffs_info(s_part_label, &total, &used) == ESP_OK) {
        ESP_LOGI(TAG, "Flash SPIFFS mounted at %s (total=%u B, used=%u B)",
                 FLASH_BASE_PATH, (unsigned)total, (unsigned)used);
    }

    s_mounted = true;
    s_active_backend = RAF_STORAGE_FLASH;
    return ESP_OK;
}

static esp_err_t mount_sd_spi(const raf_hal_storage_cfg_t *cfg)
{
    if (cfg == NULL || cfg->sd_mosi_pin < 0 || cfg->sd_miso_pin < 0 ||
        cfg->sd_sclk_pin < 0 || cfg->sd_cs_pin < 0) {
        return ESP_ERR_INVALID_ARG;
    }

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    s_sd_host = (spi_host_device_t)host.slot;
    if (cfg->sd_max_freq_khz > 0U) {
        host.max_freq_khz = (int)cfg->sd_max_freq_khz;
    }

    const spi_bus_config_t bus_cfg = {
        .mosi_io_num     = cfg->sd_mosi_pin,
        .miso_io_num     = cfg->sd_miso_pin,
        .sclk_io_num     = cfg->sd_sclk_pin,
        .quadwp_io_num   = -1,
        .quadhd_io_num   = -1,
        .max_transfer_sz = 4096,
    };

    esp_err_t err = spi_bus_initialize(s_sd_host, &bus_cfg, SDSPI_DEFAULT_DMA);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "spi_bus_initialize SD failed: %s", esp_err_to_name(err));
        return err;
    }
    s_spi_bus_init = true;

    sdspi_device_config_t slot_cfg = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_cfg.gpio_cs = (gpio_num_t)cfg->sd_cs_pin;
    slot_cfg.host_id = s_sd_host;

    const esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {
        .format_if_mount_failed = false,
        .max_files              = 4,
        .allocation_unit_size   = 16 * 1024,
    };

    err = esp_vfs_fat_sdspi_mount(SD_BASE_PATH, &host, &slot_cfg,
                                  &mount_cfg, &s_sd_card);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SD Card mount failed (%s)", esp_err_to_name(err));
        (void)spi_bus_free(s_sd_host);
        s_spi_bus_init = false;
        s_sd_card = NULL;
        return err;
    }

    ESP_LOGI(TAG, "SD Card mounted at %s (MOSI=%d MISO=%d SCLK=%d CS=%d)",
             SD_BASE_PATH, cfg->sd_mosi_pin, cfg->sd_miso_pin,
             cfg->sd_sclk_pin, cfg->sd_cs_pin);
    s_mounted = true;
    s_active_backend = RAF_STORAGE_SD_SPI;
    return ESP_OK;
}

esp_err_t raf_hal_storage_mount(const raf_hal_storage_cfg_t *cfg,
                                const char **out_base_path,
                                raf_hal_storage_backend_t *out_active_backend)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_mounted) {
        if (out_base_path != NULL) {
            *out_base_path = (s_active_backend == RAF_STORAGE_SD_SPI)
                                 ? SD_BASE_PATH : FLASH_BASE_PATH;
        }
        if (out_active_backend != NULL) {
            *out_active_backend = s_active_backend;
        }
        return ESP_OK;
    }

    esp_err_t err = ESP_FAIL;

    if (cfg->backend == RAF_STORAGE_SD_SPI) {
        err = mount_sd_spi(cfg);
    } else if (cfg->backend == RAF_STORAGE_AUTO) {
        err = mount_sd_spi(cfg);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "SD Card not detected, falling back to Flash SPIFFS");
            err = mount_flash(cfg);
        }
    } else {
        err = mount_flash(cfg);
    }

    if (err == ESP_OK) {
        if (out_base_path != NULL) {
            *out_base_path = (s_active_backend == RAF_STORAGE_SD_SPI)
                                 ? SD_BASE_PATH : FLASH_BASE_PATH;
        }
        if (out_active_backend != NULL) {
            *out_active_backend = s_active_backend;
        }
    }
    return err;
}

esp_err_t raf_hal_storage_unmount(void)
{
    if (!s_mounted) {
        return ESP_OK;
    }

    if (s_active_backend == RAF_STORAGE_SD_SPI) {
        if (s_sd_card != NULL) {
            (void)esp_vfs_fat_sdcard_unmount(SD_BASE_PATH, s_sd_card);
            s_sd_card = NULL;
        }
        if (s_spi_bus_init) {
            (void)spi_bus_free(s_sd_host);
            s_spi_bus_init = false;
        }
    } else {
        (void)esp_vfs_spiffs_unregister(s_part_label);
    }

    s_mounted = false;
    return ESP_OK;
}

bool raf_hal_storage_is_mounted(void)
{
    return s_mounted;
}

raf_hal_storage_backend_t raf_hal_storage_get_backend(void)
{
    return s_active_backend;
}

const char *raf_hal_storage_backend_name(raf_hal_storage_backend_t b)
{
    switch (b) {
    case RAF_STORAGE_FLASH:  return "FLASH";
    case RAF_STORAGE_SD_SPI: return "SD_SPI";
    case RAF_STORAGE_AUTO:   return "AUTO";
    default:                 return "UNKNOWN";
    }
}

esp_err_t raf_hal_storage_get_space(uint64_t *total_bytes, uint64_t *used_bytes)
{
    if (!s_mounted) {
        return ESP_ERR_INVALID_STATE;
    }

    if (s_active_backend == RAF_STORAGE_SD_SPI) {
        uint64_t total = 0;
        uint64_t free_b = 0;
        esp_err_t err = esp_vfs_fat_info(SD_BASE_PATH, &total, &free_b);
        if (err != ESP_OK) {
            return err;
        }
        if (total_bytes != NULL) *total_bytes = total;
        if (used_bytes != NULL)  *used_bytes = (total >= free_b) ? (total - free_b) : 0ULL;
        return ESP_OK;
    }

    size_t total = 0;
    size_t used = 0;
    esp_err_t err = esp_spiffs_info(s_part_label, &total, &used);
    if (err != ESP_OK) {
        return err;
    }
    if (total_bytes != NULL) *total_bytes = (uint64_t)total;
    if (used_bytes != NULL)  *used_bytes = (uint64_t)used;
    return ESP_OK;
}
