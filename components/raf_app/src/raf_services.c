/*
 * raf_services.c
 *
 *  RAF App - Opt-In Service Facade Implementation
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#include "raf_services.h"

#include <string.h>

#include "esp_log.h"

#include "raf_app.h"
#include "raf_app_runner.h"

static const char *TAG = "RAF_SVC";

static raf_com_cfg_t        s_com_cfg;
static raf_logger_cfg_t     s_logger_cfg;
static raf_ble_cfg_t        s_ble_cfg;
static raf_ota_cfg_t        s_ota_cfg;
static bool                 s_wired_enabled = false;
static bool                 s_wifi_mqtt_enabled = false;
static bool                 s_logger_enabled = false;
static bool                 s_ble_enabled = false;
static bool                 s_ota_enabled = false;
static raf_com_link_rx_cb_t s_link_rx_cb = NULL;
static void                *s_link_rx_ctx = NULL;
static raf_ble_rx_cb_t      s_ble_rx_cb = NULL;
static void                *s_ble_rx_ctx = NULL;

static void copy_com_base(const raf_com_cfg_t *cfg)
{
    if (s_com_cfg.device_id == NULL) {
        s_com_cfg.device_id = (cfg->device_id != NULL && cfg->device_id[0] != '\0')
                                  ? cfg->device_id : "raf-device";
    }
    if (s_com_cfg.device_model == NULL) {
        s_com_cfg.device_model = cfg->device_model;
    }
    if (s_com_cfg.fw_version == NULL) {
        s_com_cfg.fw_version = cfg->fw_version;
    }

    if (s_com_cfg.buffer.buffer_bytes == 0U) {
        s_com_cfg.buffer.buffer_bytes =
            (cfg->buffer.buffer_bytes > 0U) ? cfg->buffer.buffer_bytes : 4096U;
    }
    if (s_com_cfg.buffer.ttl_ms == 0U) {
        s_com_cfg.buffer.ttl_ms =
            (cfg->buffer.ttl_ms > 0U) ? cfg->buffer.ttl_ms : 600000U;
    }
    if (s_com_cfg.buffer.cmd_queue_depth <= 0) {
        s_com_cfg.buffer.cmd_queue_depth =
            (cfg->buffer.cmd_queue_depth > 0) ? cfg->buffer.cmd_queue_depth : 8;
    }
}

void raf_services_reset(void)
{
    memset(&s_com_cfg, 0, sizeof(s_com_cfg));
    memset(&s_logger_cfg, 0, sizeof(s_logger_cfg));
    memset(&s_ble_cfg, 0, sizeof(s_ble_cfg));
    memset(&s_ota_cfg, 0, sizeof(s_ota_cfg));
    s_wired_enabled = false;
    s_wifi_mqtt_enabled = false;
    s_logger_enabled = false;
    s_ble_enabled = false;
    s_ota_enabled = false;
    s_link_rx_cb = NULL;
    s_link_rx_ctx = NULL;
    s_ble_rx_cb = NULL;
    s_ble_rx_ctx = NULL;
}

esp_err_t raf_service_wired_enable(const raf_com_cfg_t *cfg,
                                   raf_com_link_rx_cb_t rx_cb,
                                   void *ctx)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    copy_com_base(cfg);
    s_com_cfg.uart = cfg->uart;
    s_com_cfg.can  = cfg->can;
    s_com_cfg.enabled = true;
    s_link_rx_cb  = rx_cb;
    s_link_rx_ctx = ctx;
    s_wired_enabled = true;
    return ESP_OK;
}

esp_err_t raf_service_wifi_mqtt_enable(const raf_com_cfg_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    copy_com_base(cfg);
    s_com_cfg.wifi   = cfg->wifi;
    s_com_cfg.mqtt   = cfg->mqtt;
    s_com_cfg.health = cfg->health;
    s_com_cfg.enabled = true;
    s_wifi_mqtt_enabled = true;
    return ESP_OK;
}

esp_err_t raf_service_logger_enable(const raf_logger_cfg_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    s_logger_cfg = *cfg;
    s_logger_enabled = true;
    return ESP_OK;
}

esp_err_t raf_service_ble_enable(const raf_ble_cfg_t *cfg,
                                 raf_ble_rx_cb_t rx_cb,
                                 void *ctx)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    s_ble_cfg = *cfg;
    s_ble_rx_cb = rx_cb;
    s_ble_rx_ctx = ctx;
    s_ble_enabled = true;
    return ESP_OK;
}

esp_err_t raf_service_ota_enable(const raf_ota_cfg_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    s_ota_cfg = *cfg;
    s_ota_enabled = true;
    return ESP_OK;
}

esp_err_t raf_services_boot(const struct raf_module_s *modules,
                            size_t module_count)
{
    ESP_LOGI(TAG,
             "active services: wired=%d wifi_mqtt=%d logger=%d ble=%d ota=%d",
             s_wired_enabled ? 1 : 0,
             s_wifi_mqtt_enabled ? 1 : 0,
             s_logger_enabled ? 1 : 0,
             s_ble_enabled ? 1 : 0,
             s_ota_enabled ? 1 : 0);

    if (s_ota_enabled) {
        esp_err_t oerr = raf_ota_init(&s_ota_cfg);
        if (oerr != ESP_OK) {
            ESP_LOGW(TAG, "OTA init failed (%s); continuing without OTA",
                     esp_err_to_name(oerr));
        }
    }

    if (s_logger_enabled) {
        esp_err_t lerr = raf_logger_init(&s_logger_cfg);
        if (lerr == ESP_OK) {
            lerr = raf_logger_start();
        }
        if (lerr != ESP_OK) {
            ESP_LOGW(TAG, "data logger failed to start (%s); continuing without logger",
                     esp_err_to_name(lerr));
        }
    }

    if (s_ble_enabled) {
        esp_err_t berr = raf_ble_init(&s_ble_cfg);
        if (berr == ESP_OK) {
            (void)raf_ble_set_rx_cb(s_ble_rx_cb, s_ble_rx_ctx);
            berr = raf_ble_start();
        }
        if (berr != ESP_OK) {
            ESP_LOGW(TAG, "BLE failed to start (%s); continuing without BLE",
                     esp_err_to_name(berr));
        }
    }

    const raf_app_cfg_t app_cfg = {
        .com          = s_com_cfg,
        .modules      = modules,
        .module_count = module_count,
        .link_rx_cb   = s_link_rx_cb,
        .link_rx_ctx  = s_link_rx_ctx,
    };

    return raf_app_boot(&app_cfg);
}

bool raf_service_is_wired_enabled(void)
{
    return s_wired_enabled;
}

bool raf_service_is_wifi_mqtt_enabled(void)
{
    return s_wifi_mqtt_enabled;
}

bool raf_service_is_logger_enabled(void)
{
    return s_logger_enabled;
}

bool raf_service_is_ble_enabled(void)
{
    return s_ble_enabled;
}

bool raf_service_is_ota_enabled(void)
{
    return s_ota_enabled;
}
