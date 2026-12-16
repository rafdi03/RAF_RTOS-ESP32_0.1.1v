/*
 * raf_com_mqtt.c
 *
 *  RAF Com - MQTT Transport (Fase 3a)
 *
 *  Desain (sesuai kontrak 3b/3c):
 *    - Sink buffer = raf_com_mqtt_publish_now (topic, data, len, qos, ctx).
 *    - Subscribe fn cmd = raf_com_mqtt_subscribe (topic, qos, ctx).
 *    - MQTT_EVENT_DATA dipush ke queue cmd via raf_com_cmd_queue_push
 *      (non-blocking, tidak ada parsing di sini).
 *
 *  Event handler MQTT memakai signature esp_event:
 *    void (*)(void *arg, esp_event_base_t base, int32_t event_id,
 *               void *event_data)
 * dan event_data berisi pointer ke esp_mqtt_event_t.
 *
 *  Semua fungsi transport ini TIDAK meng-include app_config.h;
 *  config dibaca via raf_com_get_config().
 */

#include "raf_com_mqtt.h"

#include <string.h>

#include "esp_log.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "mqtt_client.h"

#include "raf_com_event.h"
#include "raf_com_buffer.h"
#include "raf_com_cmd.h"

static const char *TAG = "RAF_MQTT";

static esp_mqtt_client_handle_t s_client = NULL;
static raf_com_mqtt_status_t    s_status;
static volatile bool            s_started = false;

/* Sink untuk buffer: signature dari raf_com_buffer.h sink_t
 * (const char *topic, const char *data, int len, int qos, void *ctx). */
static esp_err_t mqtt_sink(const char *topic, const char *data,
                            int len, int qos, void *ctx)
{
    (void)ctx;
    return raf_com_mqtt_publish_now(topic, data, len, qos);
}

/* Subscribe fn untuk cmd: signature dari raf_com_cmd.h
 * (const char *topic, int qos, void *ctx). */
static esp_err_t mqtt_subscribe_fn(const char *topic, int qos, void *ctx)
{
    (void)ctx;
    return raf_com_mqtt_subscribe(topic, qos);
}

/* ============================================================
 * Event handler MQTT
 * ============================================================ */
static void mqtt_event_handler(void *arg, esp_event_base_t base,
                               int32_t event_id, void *event_data)
{
    (void)arg;
    (void)base;

    esp_mqtt_event_t *ev = (esp_mqtt_event_t *)event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED: {
        const raf_com_cfg_t *cfg = raf_com_get_config();

        s_status.connected = true;
        s_status.connect_count++;

        /* LWT online: kirim nilai online (mis. "1"). */
        if (cfg != NULL &&
            cfg->mqtt.lwt_topic != NULL &&
            cfg->mqtt.lwt_online != NULL &&
            cfg->mqtt.lwt_online[0] != '\0') {
            (void)raf_com_mqtt_publish_now(cfg->mqtt.lwt_topic,
                                            cfg->mqtt.lwt_online,
                                            (int)strlen(cfg->mqtt.lwt_online),
                                            1);
        }

        (void)raf_com_event_publish(RAF_EV_MQTT_CONNECTED, 0);

        ESP_LOGI(TAG, "connected (n=%lu)",
                 (unsigned long)s_status.connect_count);
        break;
    }

    case MQTT_EVENT_DISCONNECTED: {
        s_status.connected = false;
        s_status.disconnect_count++;
        (void)raf_com_event_publish(RAF_EV_MQTT_DISCONNECTED, 0);
        ESP_LOGW(TAG, "disconnected (n=%lu)",
                 (unsigned long)s_status.disconnect_count);
        break;
    }

    case MQTT_EVENT_DATA: {
        /* Pindah ke queue cmd. Tidak ada parsing di sini
         * (aturan R1: task MQTT hanya menyalin). */
        if (ev->topic != NULL && ev->topic_len > 0 &&
            ev->data != NULL) {
            (void)raf_com_cmd_queue_push(ev->topic, ev->topic_len,
                                         ev->data, ev->data_len);
        }
        break;
    }

    case MQTT_EVENT_ERROR: {
        if (ev->error_handle != NULL) {
            s_status.last_error = ev->error_handle->error_type;
            ESP_LOGW(TAG, "error type=%d", (int)ev->error_handle->error_type);
        }
        break;
    }

    default:
        break;
    }
}

/* ============================================================
 * Lifecycle
 * ============================================================ */
esp_err_t raf_com_mqtt_start(void)
{
    if (s_started) {
        return ESP_ERR_INVALID_STATE;
    }

    const raf_com_cfg_t *cfg = raf_com_get_config();
    if (cfg != NULL && !cfg->mqtt.enabled) {
        ESP_LOGI(TAG, "MQTT dinonaktifkan");
        return ESP_OK;
    }
    if (cfg == NULL || cfg->mqtt.uri == NULL || cfg->mqtt.uri[0] == '\0') {
        ESP_LOGE(TAG, "mqtt start: config belum ada uri");
        return ESP_ERR_INVALID_ARG;
    }

    esp_mqtt_client_config_t mc;
    memset(&mc, 0, sizeof(mc));

    mc.broker.address.uri = cfg->mqtt.uri;
    if (cfg->device_id != NULL) {
        mc.credentials.client_id = cfg->device_id;
    }
    if (cfg->mqtt.user != NULL && cfg->mqtt.user[0] != '\0') {
        mc.credentials.username = cfg->mqtt.user;
    }
    if (cfg->mqtt.pass != NULL && cfg->mqtt.pass[0] != '\0') {
        mc.credentials.authentication.password = cfg->mqtt.pass;
    }
    if (cfg->mqtt.keepalive_s > 0) {
        mc.session.keepalive = cfg->mqtt.keepalive_s;
    }
    if (cfg->mqtt.lwt_topic != NULL &&
        cfg->mqtt.lwt_offline != NULL &&
        cfg->mqtt.lwt_offline[0] != '\0') {
        mc.session.last_will.topic = cfg->mqtt.lwt_topic;
        mc.session.last_will.msg = cfg->mqtt.lwt_offline;
        mc.session.last_will.msg_len = (int)strlen(cfg->mqtt.lwt_offline);
        mc.session.last_will.qos = 1;
        mc.session.last_will.retain = true;
    }
    mc.network.reconnect_timeout_ms = 5000;

    s_client = esp_mqtt_client_init(&mc);
    if (s_client == NULL) {
        ESP_LOGE(TAG, "mqtt init gagal");
        return ESP_FAIL;
    }

    ESP_RETURN_ON_ERROR(
        esp_mqtt_client_register_event(s_client, MQTT_EVENT_ANY,
                                        mqtt_event_handler, NULL),
        TAG, "reg event");

    ESP_RETURN_ON_ERROR(esp_mqtt_client_start(s_client), TAG, "start");

    /* Bind transport: buffer sink + cmd subscribe fn.
     * Ini memastikan buffer/cmd tetap generic dan tidak
     * perlu diubah untuk MQTT. */
    ESP_RETURN_ON_ERROR(
        raf_com_buffer_set_sink(mqtt_sink, NULL),
        TAG, "bind buffer sink");

    ESP_RETURN_ON_ERROR(
        raf_com_cmd_set_subscribe_fn(mqtt_subscribe_fn, NULL),
        TAG, "bind cmd subscribe fn");

    s_started = true;

    ESP_LOGI(TAG, "start, uri=%s client_id=%s",
             cfg->mqtt.uri,
             (cfg->device_id != NULL) ? cfg->device_id : "-");
    return ESP_OK;
}

esp_err_t raf_com_mqtt_stop(void)
{
    if (!s_started) {
        return ESP_OK;
    }

    if (s_client != NULL) {
        (void)esp_mqtt_client_stop(s_client);
        (void)esp_mqtt_client_destroy(s_client);
        s_client = NULL;
    }

    /* Lepas binding supaya tidak ada transport yang menang. */
    (void)raf_com_buffer_set_sink(NULL, NULL);
    (void)raf_com_cmd_set_subscribe_fn(NULL, NULL);

    s_started = false;
    s_status.connected = false;
    ESP_LOGI(TAG, "stop");
    return ESP_OK;
}

esp_err_t raf_com_mqtt_subscribe(const char *topic, int qos)
{
    if (!s_started || !s_status.connected) {
        return ESP_ERR_INVALID_STATE;
    }
    if (topic == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    int id = esp_mqtt_client_subscribe(s_client, topic, qos);
    if (id < 0) {
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t raf_com_mqtt_publish_now(const char *topic, const char *data,
                                   int len, int qos)
{
    if (!s_started || !s_status.connected) {
        s_status.publish_fail++;
        s_status.last_fail_ts_ms =
            (uint32_t)(esp_timer_get_time() / 1000);
        return ESP_ERR_INVALID_STATE;
    }
    if (topic == NULL || (len > 0 && data == NULL)) {
        return ESP_ERR_INVALID_ARG;
    }

    int id = esp_mqtt_client_publish(s_client, topic, data, len, qos, 0);
    if (id < 0) {
        s_status.publish_fail++;
        s_status.last_fail_ts_ms =
            (uint32_t)(esp_timer_get_time() / 1000);
        return ESP_FAIL;
    }

    s_status.publish_ok++;
    return ESP_OK;
}

raf_com_mqtt_status_t raf_com_mqtt_get_status(void)
{
    raf_com_mqtt_status_t out;
    out.connected = s_status.connected;
    out.connect_count = s_status.connect_count;
    out.disconnect_count = s_status.disconnect_count;
    out.publish_ok = s_status.publish_ok;
    out.publish_fail = s_status.publish_fail;
    out.last_fail_ts_ms = s_status.last_fail_ts_ms;
    out.last_error = s_status.last_error;
    return out;
}
