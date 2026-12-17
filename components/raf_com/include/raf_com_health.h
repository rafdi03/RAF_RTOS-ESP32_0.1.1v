/*
 * raf_com_health.h
 *
 *  RAF Com - Health Beacon (Phase 3d)
 *
 *  Task "raf_health" runs every cfg->health.period_ms and publishes
 *  a compact JSON payload to the topic in raf_com_cfg_t (health.topic).
 *  The snapshot is taken from authoritative sources: WiFi status, MQTT
 *  status, netmgr status, heap, buffer count, and commands dispatched.
 */

#ifndef RAF_COM_HEALTH_H_
#define RAF_COM_HEALTH_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Device health snapshot.
 *
 * STABILITY: EXTENDED (v1.x). New fields may only be appended at the end.
 */
typedef struct {
    uint32_t uptime_s;
    uint32_t free_heap;
    uint32_t min_free_heap;
    int8_t   wifi_rssi;
    bool     wifi_connected;
    bool     mqtt_connected;
    uint32_t wifi_reconnects;
    uint32_t mqtt_reconnects;
    uint32_t buffer_count;
    uint32_t cmd_dispatched;
    int32_t  last_error;
} raf_com_health_t;

esp_err_t raf_com_health_start(void);
esp_err_t raf_com_health_stop(void);
raf_com_health_t raf_com_health_get(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_HEALTH_H_ */
