/*
 * raf_ota.c
 *
 *  RAF OTA - Non-Blocking OTA Firmware Update Service Implementation (Layer 3)
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#include "raf_ota.h"

#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "raf_hal_ota.h"
#include "raf_hal_sys.h"

static const char *TAG = "RAF_OTA";

#define OTA_TASK_STACK 6144U
#define OTA_URL_MAX    256U

static bool                    s_initialized = false;
static raf_ota_cfg_t           s_cfg;
static SemaphoreHandle_t       s_lock = NULL;
static volatile raf_ota_state_t s_state = RAF_OTA_IDLE;
static volatile esp_err_t      s_last_err = ESP_OK;
static TaskHandle_t            s_task = NULL;
static char                    s_active_url[OTA_URL_MAX];

static bool is_valid_url(const char *url)
{
    if (url == NULL || url[0] == '\0') {
        return false;
    }
    return (strncmp(url, "http://", 7) == 0) ||
           (strncmp(url, "https://", 8) == 0);
}

static void ota_worker_task(void *arg)
{
    (void)arg;

    esp_err_t err = raf_hal_ota_perform(s_active_url,
                                        s_cfg.cert_pem,
                                        s_cfg.timeout_ms);

    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
    s_last_err = err;
    s_state = (err == ESP_OK) ? RAF_OTA_SUCCESS : RAF_OTA_FAILED;
    s_task = NULL;
    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }

    if (err == ESP_OK && s_cfg.auto_reboot) {
        ESP_LOGI(TAG, "rebooting in 500 ms into new firmware...");
        raf_hal_delay_ms(500);
        raf_hal_reboot();
    }

    vTaskDelete(NULL);
}

esp_err_t raf_ota_init(const raf_ota_cfg_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    s_cfg = *cfg;
    s_state = RAF_OTA_IDLE;
    s_last_err = ESP_OK;

    if (s_cfg.auto_confirm_on_boot) {
        (void)raf_hal_ota_confirm_running_app();
    }

    char part[16];
    raf_hal_ota_get_running_partition(part, sizeof(part));

    s_initialized = true;
    ESP_LOGI(TAG, "init OK (running=%s, default_url=%s)",
             (part[0] != '\0') ? part : "-",
             (s_cfg.default_url != NULL) ? s_cfg.default_url : "-");
    return ESP_OK;
}

esp_err_t raf_ota_deinit(void)
{
    if (!s_initialized) {
        return ESP_OK;
    }
    if (s_state == RAF_OTA_IN_PROGRESS) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_lock != NULL) {
        vSemaphoreDelete(s_lock);
        s_lock = NULL;
    }
    s_initialized = false;
    return ESP_OK;
}

esp_err_t raf_ota_start(const char *url_override)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    const char *url = (url_override != NULL && url_override[0] != '\0')
                          ? url_override : s_cfg.default_url;
    if (!is_valid_url(url)) {
        ESP_LOGW(TAG, "invalid OTA URL (must start with http:// or https://)");
        return ESP_ERR_INVALID_ARG;
    }
    if (strlen(url) >= sizeof(s_active_url)) {
        return ESP_ERR_INVALID_SIZE;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_state == RAF_OTA_IN_PROGRESS || s_task != NULL) {
        xSemaphoreGive(s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    strncpy(s_active_url, url, sizeof(s_active_url) - 1U);
    s_active_url[sizeof(s_active_url) - 1U] = '\0';
    s_state = RAF_OTA_IN_PROGRESS;
    s_last_err = ESP_OK;
    xSemaphoreGive(s_lock);

    if (xTaskCreate(ota_worker_task, "raf_ota", OTA_TASK_STACK, NULL,
                    3, &s_task) != pdPASS) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_state = RAF_OTA_FAILED;
        s_last_err = ESP_ERR_NO_MEM;
        s_task = NULL;
        xSemaphoreGive(s_lock);
        return ESP_ERR_NO_MEM;
    }

    return ESP_OK;
}

raf_ota_status_t raf_ota_get_status(void)
{
    raf_ota_status_t st;
    memset(&st, 0, sizeof(st));
    st.initialized = s_initialized;
    if (!s_initialized || s_lock == NULL) {
        return st;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    st.state = s_state;
    st.last_err = s_last_err;
    xSemaphoreGive(s_lock);

    raf_hal_ota_get_running_partition(st.running_partition,
                                      sizeof(st.running_partition));
    return st;
}

const char *raf_ota_state_name(raf_ota_state_t st)
{
    switch (st) {
    case RAF_OTA_IDLE:        return "IDLE";
    case RAF_OTA_IN_PROGRESS: return "IN_PROGRESS";
    case RAF_OTA_SUCCESS:     return "SUCCESS";
    case RAF_OTA_FAILED:      return "FAILED";
    default:                  return "UNKNOWN";
    }
}

bool raf_ota_is_busy(void)
{
    return (s_state == RAF_OTA_IN_PROGRESS);
}
