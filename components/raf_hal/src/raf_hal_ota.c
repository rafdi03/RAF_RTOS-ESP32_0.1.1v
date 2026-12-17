/*
 * raf_hal_ota.c
 *
 *  RAF HAL - ESP32 HTTPS/HTTP OTA and Rollback Implementation
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#include "raf_hal_ota.h"

#include <string.h>

#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "esp_log.h"
#include "esp_ota_ops.h"

static const char *TAG = "RAF_HAL_OTA";

esp_err_t raf_hal_ota_confirm_running_app(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running == NULL) {
        return ESP_OK;
    }

    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    if (esp_ota_get_state_partition(running, &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "OTA image on '%s' confirmed valid (rollback cancelled)",
                     running->label);
        } else {
            ESP_LOGE(TAG, "OTA confirmation failed: %s", esp_err_to_name(err));
        }
        return err;
    }

    return ESP_OK;
}

esp_err_t raf_hal_ota_perform(const char *url,
                              const char *cert_pem,
                              uint32_t timeout_ms)
{
    if (url == NULL || url[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }

    const esp_http_client_config_t http_cfg = {
        .url                        = url,
        .cert_pem                   = cert_pem,
        .timeout_ms                 = (timeout_ms > 0U) ? (int)timeout_ms : 15000,
        .keep_alive_enable          = true,
        .skip_cert_common_name_check = (cert_pem == NULL),
    };

    const esp_https_ota_config_t ota_cfg = {
        .http_config = &http_cfg,
    };

    ESP_LOGI(TAG, "starting OTA download from: %s", url);
    esp_err_t err = esp_https_ota(&ota_cfg);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "OTA complete and ready to boot into new partition");
    } else {
        ESP_LOGE(TAG, "OTA failed: %s", esp_err_to_name(err));
    }
    return err;
}

void raf_hal_ota_get_running_partition(char *out_label, size_t max_len)
{
    if (out_label == NULL || max_len == 0U) {
        return;
    }
    out_label[0] = '\0';

    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running != NULL) {
        strncpy(out_label, running->label, max_len - 1U);
        out_label[max_len - 1U] = '\0';
    }
}
