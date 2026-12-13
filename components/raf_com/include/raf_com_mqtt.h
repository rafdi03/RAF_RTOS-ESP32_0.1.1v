/*
 * raf_com_mqtt.h
 *
 *  RAF Com - MQTT Transport (Fase 3a)
 *
 *  Peran modul:
 *    - membuat esp_mqtt client (LWT dari cfg->mqtt)
 *    - menerima event MQTT dan meneruskannya:
 *        MQTT_EVENT_CONNECTED -> publish LWT online + event bus
 *        MQTT_EVENT_DISCONNECTED -> event bus
 *        MQTT_EVENT_DATA -> push ke queue cmd (raf_com_cmd_queue_push)
 *    - sink buffer: raf_com_mqtt_publish_now()
 *    - subscribe fn cmd: raf_com_mqtt_subscribe(topic, qos)
 *
 *  Modul ini TIDAK meng-include app_config.h; semuanya via raf_com_cfg_t.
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

/** @brief Inisialisasi client MQTT. Dipanggil raf_com_start() setelah netmgr. */
esp_err_t raf_com_mqtt_start(void);

/** @brief Hentikan client MQTT. Dipanggil raf_com_stop(). */
esp_err_t raf_com_mqtt_stop(void);

/** @brief Subscribe topik ke broker. Hanya bila connected. */
esp_err_t raf_com_mqtt_subscribe(const char *topic, int qos);

/** @brief Publish sekali (langsung ke broker). Bisa dipanggil dari sink
 *          buffer dan dari publish publik raf_com_publish().
 *
 * @retval ESP_OK              terkirim
 * @retval ESP_ERR_INVALID_STATE client belum start atau belum connected
 * @retval ESP_FAIL            broker menolak
 */
esp_err_t raf_com_mqtt_publish_now(const char *topic, const char *data,
                                   int len, int qos);

/** @brief Snapshot status MQTT (aman dari task mana pun). */
raf_com_mqtt_status_t raf_com_mqtt_get_status(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_MQTT_H_ */
