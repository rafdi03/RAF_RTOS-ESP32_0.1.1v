/*
 * raf_mod_relay.c
 *
 *  RAF Modules - Generic Single Relay Implementation
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#include "raf_mod_relay.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "raf_com.h"

static const char *TAG = "RAF_MOD_RELAY";

static raf_mod_relay_cfg_t s_cfg;
static bool                s_configured = false;
static bool                s_initialized = false;
static SemaphoreHandle_t   s_lock = NULL;
static bool                s_on = false;
static uint32_t            s_changes = 0;
static char                s_last_src[16] = "boot";
static bool                s_dirty = true;
static uint32_t            s_tick_div = 0;

static void apply_gpio(bool on)
{
    const int level = on ? s_cfg.active_level : !s_cfg.active_level;
    gpio_set_level((gpio_num_t)s_cfg.pin, level);
}

static bool str_contains_ci(const char *haystack, const char *needle)
{
    if (haystack == NULL || needle == NULL) {
        return false;
    }
    const size_t nlen = strlen(needle);
    if (nlen == 0) {
        return false;
    }
    for (const char *p = haystack; *p != '\0'; p++) {
        if (strncasecmp(p, needle, nlen) == 0) {
            return true;
        }
    }
    return false;
}

static void on_mqtt_relay_cmd(const char *topic, const char *data,
                              size_t len, void *arg)
{
    (void)topic;
    (void)arg;

    if (data == NULL || len == 0) {
        return;
    }

    char buf[64];
    const size_t copy_len = (len < sizeof(buf) - 1) ? len : (sizeof(buf) - 1);
    memcpy(buf, data, copy_len);
    buf[copy_len] = '\0';

    ESP_LOGI(TAG, "MQTT cmd: %s", buf);

    if (str_contains_ci(buf, "toggle")) {
        raf_mod_relay_toggle("mqtt");
    } else if (strcmp(buf, "1") == 0 || str_contains_ci(buf, "\"on\":true") ||
               str_contains_ci(buf, "\"state\":1") ||
               str_contains_ci(buf, "on")) {
        if (str_contains_ci(buf, "off")) {
            raf_mod_relay_set(false, "mqtt");
        } else {
            raf_mod_relay_set(true, "mqtt");
        }
    } else if (strcmp(buf, "0") == 0 || str_contains_ci(buf, "\"on\":false") ||
               str_contains_ci(buf, "\"state\":0") ||
               str_contains_ci(buf, "false") ||
               str_contains_ci(buf, "off")) {
        raf_mod_relay_set(false, "mqtt");
    } else {
        ESP_LOGW(TAG, "perintah relay tidak dikenal: %s", buf);
    }
}

esp_err_t raf_mod_relay_configure(const raf_mod_relay_cfg_t *cfg)
{
    if (cfg == NULL || cfg->topic_state == NULL || cfg->topic_cmd == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    s_cfg = *cfg;
    s_configured = true;
    return ESP_OK;
}

esp_err_t raf_mod_relay_init(void)
{
    if (!s_configured) {
        return ESP_ERR_INVALID_STATE;
    }

    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    gpio_config_t io = {
        .pin_bit_mask = (1ULL << s_cfg.pin),
        .mode         = GPIO_MODE_OUTPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };

    esp_err_t err = gpio_config(&io);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "gpio_config gagal: %s", esp_err_to_name(err));
        return err;
    }

    s_on = false;
    apply_gpio(false);

    err = raf_com_cmd_register(s_cfg.topic_cmd, on_mqtt_relay_cmd, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "daftar cmd MQTT gagal: %s", esp_err_to_name(err));
        return err;
    }

    s_initialized = true;
    ESP_LOGI(TAG, "init OK (GPIO %d, active=%d, state=OFF)",
             s_cfg.pin, s_cfg.active_level);
    return ESP_OK;
}

void raf_mod_relay_set(bool on, const char *source)
{
    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }

    const bool changed = (s_on != on);
    s_on = on;
    apply_gpio(on);

    if (changed) {
        s_changes++;
        s_dirty = true;
    }

    if (source != NULL) {
        strncpy(s_last_src, source, sizeof(s_last_src) - 1);
        s_last_src[sizeof(s_last_src) - 1] = '\0';
    }

    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }

    ESP_LOGI(TAG, "relay -> %s (src=%s)", on ? "ON" : "OFF",
             (source != NULL) ? source : "-");
}

void raf_mod_relay_toggle(const char *source)
{
    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }

    s_on = !s_on;
    const bool on = s_on;
    apply_gpio(on);
    s_changes++;
    s_dirty = true;

    if (source != NULL) {
        strncpy(s_last_src, source, sizeof(s_last_src) - 1);
        s_last_src[sizeof(s_last_src) - 1] = '\0';
    }

    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }

    ESP_LOGI(TAG, "relay -> %s (src=%s, toggle)", on ? "ON" : "OFF",
             (source != NULL) ? source : "-");
}

bool raf_mod_relay_is_on(void)
{
    bool v = false;
    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
    v = s_on;
    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }
    return v;
}

bool raf_mod_relay_is_healthy(void)
{
    return s_initialized;
}

raf_mod_relay_status_t raf_mod_relay_get_status(void)
{
    raf_mod_relay_status_t st;
    memset(&st, 0, sizeof(st));

    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
    st.on = s_on;
    st.change_count = s_changes;
    strncpy(st.last_source, s_last_src, sizeof(st.last_source) - 1);
    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }
    return st;
}

void raf_mod_relay_task(void *arg)
{
    (void)arg;

    s_tick_div++;
    bool should_pub = false;

    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
    if (s_dirty || (s_tick_div >= 10)) {
        should_pub = true;
        s_dirty = false;
        s_tick_div = 0;
    }
    const bool on = s_on;
    const uint32_t changes = s_changes;
    char src[16];
    strncpy(src, s_last_src, sizeof(src) - 1);
    src[sizeof(src) - 1] = '\0';
    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }

    if (should_pub && raf_com_get_state() == RAF_COM_STATE_RUNNING) {
        char payload[128];
        snprintf(payload, sizeof(payload),
                 "{\"state\":%d,\"on\":%s,\"src\":\"%s\",\"changes\":%lu}",
                 on ? 1 : 0, on ? "true" : "false", src,
                 (unsigned long)changes);
        (void)raf_com_publish(s_cfg.topic_state, payload, 0);
    }
}
