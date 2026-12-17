/*
 * raf_com_health.c
 *
 *  RAF Com - Health Beacon (Phase 3d)
 *
 *  Task "raf_health" runs every cfg->health.period_ms and publishes
 *  a compact JSON payload to the topic from raf_com_cfg_t. The snapshot is
 *  taken from authoritative sources (WiFi, MQTT, netmgr), heap, buffer
 *  count, and commands dispatched.
 *
 *  No blocking in event handlers; this is a regular task.
 *  If MQTT is not yet connected, raf_com_publish() falls back to the
 *  offline buffer, so health snapshots are still queued and delivered later.
 */

#include "raf_com_health.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "raf_com.h"
#include "raf_com_buffer.h"
#include "raf_com_cmd.h"
#include "raf_com_event.h"
#include "raf_com_netmgr.h"
#include "raf_com_types.h"
#include "raf_com_wifi.h"

static const char *TAG = "RAF_HEALTH";

#define HEALTH_TASK_STACK 3072

static TaskHandle_t s_task = NULL;
static volatile bool s_running = false;
static raf_com_health_t s_snap;

/* Collect snapshot from authoritative sources. */
static raf_com_health_t raf_com_health_collect(void)
{
    raf_com_health_t s;
    memset(&s, 0, sizeof(s));

    s.uptime_s = (uint32_t)(esp_timer_get_time() / 1000000ULL);
    s.free_heap = esp_get_free_heap_size();
    s.min_free_heap = esp_get_minimum_free_heap_size();

    const raf_com_wifi_status_t w = raf_com_wifi_get_status();
    s.wifi_rssi = w.rssi;
    s.wifi_connected = w.connected;
    s.wifi_reconnects = w.connect_count;

    const raf_com_mqtt_status_t m = raf_com_mqtt_get_status();
    s.mqtt_connected = m.connected;
    s.mqtt_reconnects = m.connect_count;

    s.buffer_count = (uint32_t)raf_com_buffer_count();

    const raf_com_cmd_stats_t cs = raf_com_cmd_get_stats();
    s.cmd_dispatched = cs.dispatched;

    const raf_com_netmgr_status_t n = raf_com_netmgr_get_status();
    s.last_error = n.last_reason;

    return s;
}

/* Task "raf_health". */
static void health_task(void *arg)
{
    (void)arg;

    const raf_com_cfg_t *cfg = raf_com_get_config();
    if (cfg == NULL || !cfg->health.enabled ||
        cfg->health.topic == NULL || cfg->health.topic[0] == '\0') {
        vTaskDelete(NULL);
        return;
    }

    const uint32_t period_ms =
        (cfg->health.period_ms > 0) ? cfg->health.period_ms : 30000;
    const uint32_t warn_heap_bytes = cfg->health.warn_heap_bytes;
    const int qos = cfg->health.qos;

    ESP_LOGI(TAG, "health task running (period=%lu ms, topic=%s)",
             (unsigned long)period_ms, cfg->health.topic);

    while (s_running) {
        raf_com_health_t snap = raf_com_health_collect();
        s_snap = snap;

        char buf[192];
        int n = snprintf(buf, sizeof(buf),
            "{\"uptime\":%lu,\"heap\":%lu,\"min_heap\":%lu,"
            "\"rssi\":%d,\"wifi\":%s,\"mqtt\":%s,"
            "\"wrec\":%lu,\"mrec\":%lu,\"buf\":%lu,\"err\":%ld}",
            (unsigned long)snap.uptime_s,
            (unsigned long)snap.free_heap,
            (unsigned long)snap.min_free_heap,
            (int)snap.wifi_rssi,
            snap.wifi_connected ? "1" : "0",
            snap.mqtt_connected ? "1" : "0",
            (unsigned long)snap.wifi_reconnects,
            (unsigned long)snap.mqtt_reconnects,
            (unsigned long)snap.buffer_count,
            (long)snap.last_error);

        if (n > 0 && n < (int)sizeof(buf)) {
            (void)raf_com_publish(cfg->health.topic, buf, qos);
        }

        if (s_snap.free_heap < warn_heap_bytes) {
            ESP_LOGW(TAG, "low heap: %lu (threshold %lu)",
                     (unsigned long)s_snap.free_heap,
                     (unsigned long)warn_heap_bytes);
            (void)raf_com_event_publish(RAF_EV_HEALTH_WARN,
                                         (uint32_t)s_snap.free_heap);
        }

        vTaskDelay(pdMS_TO_TICKS(period_ms));
    }

    s_task = NULL;
    vTaskDelete(NULL);
}

/* ============================================================
 * Lifecycle
 * ============================================================ */
esp_err_t raf_com_health_start(void)
{
    if (s_task != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    const raf_com_cfg_t *cfg = raf_com_get_config();
    if (cfg != NULL && !cfg->health.enabled) {
        ESP_LOGI(TAG, "Health beacon disabled");
        return ESP_OK;
    }
    if (cfg == NULL ||
        cfg->health.topic == NULL || cfg->health.topic[0] == '\0') {
        ESP_LOGE(TAG, "health start: config has no topic");
        return ESP_ERR_INVALID_ARG;
    }

    s_running = true;

    if (xTaskCreate(health_task, "raf_health", HEALTH_TASK_STACK,
                    NULL, 2, &s_task) != pdPASS) {
        s_running = false;
        ESP_LOGE(TAG, "health start: failed to create task");
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "start, period=%lu ms, topic=%s",
             (unsigned long)cfg->health.period_ms, cfg->health.topic);
    return ESP_OK;
}

esp_err_t raf_com_health_stop(void)
{
    if (s_task == NULL) {
        return ESP_OK;
    }

    s_running = false;

    /* Wait for task to exit (max ~1 s). */
    for (int i = 0; i < 10 && s_task != NULL; i++) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    if (s_task != NULL) {
        ESP_LOGW(TAG, "health task did not stop within 1 s - force deleted");
        vTaskDelete(s_task);
        s_task = NULL;
    }

    ESP_LOGI(TAG, "stop");
    return ESP_OK;
}

raf_com_health_t raf_com_health_get(void)
{
    raf_com_health_t out;
    out = s_snap;
    return out;
}
