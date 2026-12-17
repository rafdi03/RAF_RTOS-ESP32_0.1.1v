/*
 * raf_com_mqtt.h
 *
 *  RAF Com - MQTT Transport (Phase 3a)
 *
 *  Module responsibilities:
 *    - create esp_mqtt client (LWT from cfg->mqtt)
 *    - handle MQTT events and forward them:
 *        MQTT_EVENT_CONNECTED    -> publish online LWT + event bus
 *        MQTT_EVENT_DISCONNECTED -> event bus
 *        MQTT_EVENT_DATA         -> push to cmd queue (raf_com_cmd_queue_push)
 *    - buffer sink: raf_com_mqtt_publish_now()
 *    - cmd subscribe fn: raf_com_mqtt_subscribe(topic, qos)
 *
 *  This module does NOT include app_config.h; everything comes via raf_com_cfg_t.
 */

#ifndef RAF_COM_MQTT_H_
#define RAF_COM_MQTT_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool     connected;
    uint32_t connect_count;
    uint32_t disconnect_count;
    uint32_t publish_ok;
    uint32_t publish_fail;
    uint32_t last_fail_ts_ms;
    int32_t  last_error;
} raf_com_mqtt_status_t;

/** @brief Initialize MQTT client. Called by raf_com_start() after netmgr. */
esp_err_t raf_com_mqtt_start(void);

/** @brief Stop MQTT client. Called by raf_com_stop(). */
esp_err_t raf_com_mqtt_stop(void);

/** @brief Subscribe to topic on broker. Only valid when connected. */
esp_err_t raf_com_mqtt_subscribe(const char *topic, int qos);

/** @brief Publish once (directly to broker). Can be called from buffer sink
 *         or from public raf_com_publish().
 *
 * @retval ESP_OK                sent
 * @retval ESP_ERR_INVALID_STATE client not started or not connected
 * @retval ESP_FAIL              broker rejected
 */
esp_err_t raf_com_mqtt_publish_now(const char *topic, const char *data,
                                   int len, int qos);

/** @brief MQTT status snapshot (safe from any task). */
raf_com_mqtt_status_t raf_com_mqtt_get_status(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_MQTT_H_ */
