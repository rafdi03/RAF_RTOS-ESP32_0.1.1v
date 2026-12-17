/*
 * raf_com.c
 *
 *  RAF Com - Lifecycle
 *
 *  Phase 1 : validate config, store config, status snapshot.
 *  Phase 2a: event bus (queue + dispatcher task) started in start().
 *  Phase 2b: WiFi STA driver (raf_com_wifi.c) - only publishes events.
 *  Phase 2c: netmgr (raf_com_netmgr.c) - sole owner of reconnects.
 *  Phase 3b: offline buffer (raf_com_buffer.c) - bounded, decoupled sink.
 *  Phase 3c: command dispatcher (raf_com_cmd.c) - own queue + task.
 *  Phase 3a: MQTT transport (raf_com_mqtt.c) - buffer sink + cmd subscribe
 *            fn, LWT, raf_com_publish() with buffer fallback.
 *
 *  Not yet implemented (future phases):
 *    - Phase 3d: health beacon
 *    - Phase 6 : HTTP diagnostics
 *
 *  Design note:
 *    - raf_com_stop() is intentionally INDEPENDENT from raf_stop() (raf_core).
 *      No mutually dependent framework lifecycles until both are verified
 *      on hardware.
 */

#include "raf_com.h"

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "raf_com_event.h"
#include "raf_com_netmgr.h"
#include "raf_com_wifi.h"
#include "raf_com_buffer.h"
#include "raf_com_cmd.h"
#include "raf_com_uart.h"
#include "raf_com_can.h"
#include "raf_com_link.h"

static const char *TAG = "RAF_COM";

static raf_com_cfg_t           s_cfg;
static volatile raf_com_state_t s_state = RAF_COM_STATE_UNINITIALIZED;
static SemaphoreHandle_t       s_lock        = NULL;
static int64_t                 s_init_time_us = 0;

/* ============================================================
 * Validation
 * ============================================================ */
static bool raf_com_str_valid(const char *s)
{
    return (s != NULL) && (s[0] != '\0');
}

static esp_err_t raf_com_validate(const raf_com_cfg_t *cfg)
{
    if (cfg == NULL) {
        ESP_LOGE(TAG, "cfg is NULL");
        return ESP_ERR_INVALID_ARG;
    }
    if (!raf_com_str_valid(cfg->device_id)) {
        ESP_LOGE(TAG, "device_id is empty");
        return ESP_ERR_INVALID_ARG;
    }
    if (cfg->wifi.enabled) {
        if (!raf_com_str_valid(cfg->wifi.ssid)) {
            ESP_LOGE(TAG, "wifi.ssid is empty");
            return ESP_ERR_INVALID_ARG;
        }
        if (cfg->wifi.retry_max < 0 || cfg->wifi.retry_delay_ms < 0) {
            ESP_LOGE(TAG, "negative wifi retry parameter");
            return ESP_ERR_INVALID_ARG;
        }
    }
    if (cfg->mqtt.enabled) {
        if (!raf_com_str_valid(cfg->mqtt.uri)) {
            ESP_LOGE(TAG, "mqtt.uri is empty");
            return ESP_ERR_INVALID_ARG;
        }
        if (cfg->mqtt.keepalive_s <= 0) {
            ESP_LOGE(TAG, "mqtt.keepalive_s must be > 0");
            return ESP_ERR_INVALID_ARG;
        }
    }
    if (cfg->buffer.buffer_bytes == 0) {
        ESP_LOGE(TAG, "buffer.buffer_bytes = 0");
        return ESP_ERR_INVALID_ARG;
    }
    if (cfg->buffer.cmd_queue_depth <= 0) {
        ESP_LOGE(TAG, "buffer.cmd_queue_depth must be > 0");
        return ESP_ERR_INVALID_ARG;
    }
    if (cfg->health.enabled && !raf_com_str_valid(cfg->health.topic)) {
        ESP_LOGE(TAG, "health.topic is empty");
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

/* ============================================================
 * Lifecycle
 * ============================================================ */

esp_err_t raf_com_init(const raf_com_cfg_t *cfg)
{
    if (s_state != RAF_COM_STATE_UNINITIALIZED) {
        ESP_LOGE(TAG, "raf_com_init: state %d != UNINITIALIZED", (int)s_state);
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = raf_com_validate(cfg);
    if (err != ESP_OK) {
        /* State REMAINS UNINITIALIZED: caller may fix config and call
         * init again. See contract in raf_com_types.h. */
        return err;
    }

    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        ESP_LOGE(TAG, "failed to create mutex");
        s_state = RAF_COM_STATE_ERROR;
        return ESP_ERR_NO_MEM;
    }

    /* Copy config early: wifi/netmgr modules read it during init. */
    memcpy(&s_cfg, cfg, sizeof(s_cfg));

    err = raf_com_event_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "event bus init failed: %s", esp_err_to_name(err));
        vSemaphoreDelete(s_lock);
        s_lock  = NULL;
        s_state = RAF_COM_STATE_ERROR;
        return err;
    }

    /* Phase 2b: prepare WiFi driver (not connected yet). */
    err = raf_com_wifi_init(&s_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "wifi init failed: %s", esp_err_to_name(err));
        (void)raf_com_event_deinit();
        vSemaphoreDelete(s_lock);
        s_lock  = NULL;
        s_state = RAF_COM_STATE_ERROR;
        return err;
    }

    /* Phase 2c: register event bus subscribers (must precede bus start). */
    err = raf_com_netmgr_init(&s_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "netmgr init failed: %s", esp_err_to_name(err));
        (void)raf_com_wifi_deinit();
        (void)raf_com_event_deinit();
        vSemaphoreDelete(s_lock);
        s_lock  = NULL;
        s_state = RAF_COM_STATE_ERROR;
        return err;
    }

    /* Phase 3b: offline buffer. Queue only; task created at start. */
    err = raf_com_buffer_init(&s_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "buffer init failed: %s", esp_err_to_name(err));
        (void)raf_com_netmgr_deinit();
        (void)raf_com_wifi_deinit();
        (void)raf_com_event_deinit();
        vSemaphoreDelete(s_lock);
        s_lock  = NULL;
        s_state = RAF_COM_STATE_ERROR;
        return err;
    }

    /* Phase 3c: command dispatcher. Subscribes to MQTT_CONNECTED here,
     * so must run before the event bus starts. */
    err = raf_com_cmd_init(&s_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "cmd init failed: %s", esp_err_to_name(err));
        (void)raf_com_buffer_deinit();
        (void)raf_com_netmgr_deinit();
        (void)raf_com_wifi_deinit();
        (void)raf_com_event_deinit();
        vSemaphoreDelete(s_lock);
        s_lock  = NULL;
        s_state = RAF_COM_STATE_ERROR;
        return err;
    }

    err = raf_com_uart_init(&s_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart init failed: %s", esp_err_to_name(err));
        (void)raf_com_cmd_deinit();
        (void)raf_com_buffer_deinit();
        (void)raf_com_netmgr_deinit();
        (void)raf_com_wifi_deinit();
        (void)raf_com_event_deinit();
        vSemaphoreDelete(s_lock);
        s_lock  = NULL;
        s_state = RAF_COM_STATE_ERROR;
        return err;
    }

    (void)raf_com_can_init(&s_cfg);

    err = raf_com_link_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "link init failed: %s", esp_err_to_name(err));
        (void)raf_com_can_deinit();
        (void)raf_com_uart_deinit();
        (void)raf_com_cmd_deinit();
        (void)raf_com_buffer_deinit();
        (void)raf_com_netmgr_deinit();
        (void)raf_com_wifi_deinit();
        (void)raf_com_event_deinit();
        vSemaphoreDelete(s_lock);
        s_lock  = NULL;
        s_state = RAF_COM_STATE_ERROR;
        return err;
    }

    s_init_time_us = esp_timer_get_time();
    s_state        = RAF_COM_STATE_INITIALIZED;

    ESP_LOGI(TAG, "init OK - device='%s' model='%s' fw='%s'",
             s_cfg.device_id,
             (s_cfg.device_model != NULL) ? s_cfg.device_model : "-",
             (s_cfg.fw_version != NULL) ? s_cfg.fw_version : "-");
    ESP_LOGI(TAG, "init: event bus ready; %s; buffer+cmd ready; MQTT transport ready (Phase 3a)",
             s_cfg.wifi.enabled ? "WiFi driver ready" : "WiFi disabled");

    return ESP_OK;
}

esp_err_t raf_com_start(void)
{
    if (s_state != RAF_COM_STATE_INITIALIZED) {
        ESP_LOGE(TAG, "raf_com_start: state %d != INITIALIZED", (int)s_state);
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = raf_com_event_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "raf_com_start: event bus failed: %s",
                 esp_err_to_name(err));
        return err;
    }

    /* Phase 3b: offline buffer flush task. */
    err = raf_com_buffer_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "raf_com_start: buffer failed: %s",
                 esp_err_to_name(err));
        (void)raf_com_event_stop();
        return err;
    }

    /* Phase 3c: command dispatcher task. */
    err = raf_com_cmd_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "raf_com_start: cmd failed: %s",
                 esp_err_to_name(err));
        (void)raf_com_buffer_stop();
        (void)raf_com_event_stop();
        return err;
    }

    /* Phase 2b: WiFi driver. Failure here is not a config error, so
     * state remains INITIALIZED and start may be retried. */
    if (s_cfg.wifi.enabled) {
        err = raf_com_wifi_start();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "raf_com_start: wifi failed: %s",
                     esp_err_to_name(err));
            (void)raf_com_cmd_stop();
            (void)raf_com_buffer_stop();
            (void)raf_com_event_stop();
            return err;
        }
    }

    /* Phase 2c: netmgr. From here on, only netmgr manages connections. */
    err = raf_com_netmgr_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "raf_com_start: netmgr failed: %s",
                 esp_err_to_name(err));
        (void)raf_com_cmd_stop();
        (void)raf_com_buffer_stop();
        (void)raf_com_wifi_stop();
        (void)raf_com_event_stop();
        return err;
    }

    /* Phase 3a: MQTT transport (requires network, so only when WiFi is
     * enabled). Binds buffer sink + cmd subscribe fn. */
    if (s_cfg.wifi.enabled) {
        err = raf_com_mqtt_start();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "raf_com_start: mqtt failed: %s",
                     esp_err_to_name(err));
            (void)raf_com_mqtt_stop();
            (void)raf_com_cmd_stop();
            (void)raf_com_buffer_stop();
            (void)raf_com_wifi_stop();
            (void)raf_com_netmgr_stop();
            (void)raf_com_event_stop();
            return err;
        }
    }

    /* Phase 3d: health beacon task. */
    err = raf_com_health_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "raf_com_start: health failed: %s",
                 esp_err_to_name(err));
        (void)raf_com_health_stop();
        (void)raf_com_mqtt_stop();
        (void)raf_com_cmd_stop();
        (void)raf_com_buffer_stop();
        (void)raf_com_wifi_stop();
        (void)raf_com_netmgr_stop();
        (void)raf_com_event_stop();
        return err;
    }

    err = raf_com_uart_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "raf_com_start: uart failed: %s",
                 esp_err_to_name(err));
        (void)raf_com_uart_stop();
        (void)raf_com_health_stop();
        (void)raf_com_mqtt_stop();
        (void)raf_com_cmd_stop();
        (void)raf_com_buffer_stop();
        (void)raf_com_wifi_stop();
        (void)raf_com_netmgr_stop();
        (void)raf_com_event_stop();
        return err;
    }

    (void)raf_com_can_start();

    err = raf_com_link_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "raf_com_start: link failed: %s",
                 esp_err_to_name(err));
        (void)raf_com_link_stop();
        (void)raf_com_can_stop();
        (void)raf_com_uart_stop();
        (void)raf_com_health_stop();
        (void)raf_com_mqtt_stop();
        (void)raf_com_cmd_stop();
        (void)raf_com_buffer_stop();
        (void)raf_com_wifi_stop();
        (void)raf_com_netmgr_stop();
        (void)raf_com_event_stop();
        return err;
    }

    s_state = RAF_COM_STATE_RUNNING;

    ESP_LOGI(TAG, "start OK - state RUNNING (%s)",
             s_cfg.wifi.enabled
                 ? "event bus + buffer + cmd + wifi + netmgr + mqtt"
                 : "event bus + buffer + cmd");
    return ESP_OK;
}

esp_err_t raf_com_stop(void)
{
    if (s_state != RAF_COM_STATE_RUNNING &&
        s_state != RAF_COM_STATE_INITIALIZED) {
        ESP_LOGE(TAG, "raf_com_stop: state %d cannot be stopped", (int)s_state);
        return ESP_ERR_INVALID_STATE;
    }

    /* Order matters:
     *   1. stop netmgr (no more connect calls)
     *   2. stop WiFi driver
     *   3. stop MQTT client (unbind buffer/cmd sink)
     *   4. stop cmd + buffer tasks (both may publish events, so they
     *      must stop BEFORE the event bus is shut down)
     *   5. stop event bus (no publishes after this)
     *   6. finally release resources (queues, drivers, event group)
     */
    (void)raf_com_link_stop();
    (void)raf_com_can_stop();
    (void)raf_com_uart_stop();
    (void)raf_com_netmgr_stop();
    (void)raf_com_wifi_stop();
    (void)raf_com_mqtt_stop();
    (void)raf_com_cmd_stop();
    (void)raf_com_buffer_stop();
    (void)raf_com_health_stop();

    const esp_err_t err = raf_com_event_stop();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "raf_com_stop: event stop failed: %s",
                 esp_err_to_name(err));
        return err;
    }

    (void)raf_com_link_deinit();
    (void)raf_com_can_deinit();
    (void)raf_com_uart_deinit();
    (void)raf_com_event_deinit();
    (void)raf_com_netmgr_deinit();
    (void)raf_com_wifi_deinit();
    (void)raf_com_cmd_deinit();
    (void)raf_com_buffer_deinit();

    s_state = RAF_COM_STATE_STOPPED;

    /* Mutex is intentionally NOT deleted: STOPPED is terminal in v1.0, and
     * this avoids races with still-running status readers. */
    ESP_LOGI(TAG, "stop OK - state STOPPED (terminal in v1.0)");
    return ESP_OK;
}

/* ============================================================
 * Public publish
 * ============================================================ */

esp_err_t raf_com_publish(const char *topic, const char *data, int qos)
{
    if (s_state != RAF_COM_STATE_RUNNING) {
        return ESP_ERR_INVALID_STATE;
    }
    if (topic == NULL || data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /* Try MQTT directly. If MQTT is not connected/running,
     * fall back to the offline buffer. */
    if (raf_com_mqtt_publish_now(topic, data, strlen(data), qos) == ESP_OK) {
        return ESP_OK;
    }

    return raf_com_buffer_push(topic, data, qos);
}

/* ============================================================
 * Status
 * ============================================================ */

raf_com_state_t raf_com_get_state(void)
{
    return s_state;
}

raf_com_status_t raf_com_get_status(void)
{
    raf_com_status_t st;
    memset(&st, 0, sizeof(st));

    /* Acquired outside raf_com mutex: wifi spinlock is brief and never
     * calls back into raf_com (no deadlock possible). */
    const raf_com_wifi_status_t ws = raf_com_wifi_get_status();
    const raf_com_mqtt_status_t ms = raf_com_mqtt_get_status();

    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }

    st.state = s_state;

    if (s_cfg.device_id != NULL) {
        strncpy(st.device_id, s_cfg.device_id, sizeof(st.device_id) - 1);
    }
    if (s_cfg.fw_version != NULL) {
        strncpy(st.fw_version, s_cfg.fw_version, sizeof(st.fw_version) - 1);
    }

    if (s_init_time_us > 0) {
        st.uptime_s = (uint32_t)((esp_timer_get_time() - s_init_time_us) /
                                 1000000LL);
    }

    st.wifi_connected = ws.connected;
    st.mqtt_connected = ms.connected;
    st.buffer_count   = (uint32_t)raf_com_buffer_count();

    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }

    return st;
}

const raf_com_cfg_t *raf_com_get_config(void)
{
    if (s_state != RAF_COM_STATE_INITIALIZED &&
        s_state != RAF_COM_STATE_RUNNING) {
        return NULL;
    }
    return &s_cfg;
}

esp_err_t raf_com_get_config_copy(raf_com_cfg_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_state != RAF_COM_STATE_INITIALIZED &&
        s_state != RAF_COM_STATE_RUNNING) {
        return ESP_ERR_INVALID_STATE;
    }

    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
    memcpy(out, &s_cfg, sizeof(*out));
    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }

    return ESP_OK;
}
