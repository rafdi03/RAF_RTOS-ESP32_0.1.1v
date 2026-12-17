/*
 * raf_com_cmd.h
 *
 *  RAF Com - Command Dispatcher (Phase 3c)
 *
 *  Problem solved:
 *    MQTT callbacks run in IDF's MQTT task. If we parse JSON or toggle
 *    relays inside them, the entire MQTT stack stalls. Therefore MQTT only
 *    copies messages into the queue here (xQueueSend with timeout 0), and
 *    application handlers are invoked from a separate "raf_cmd" task.
 *
 *  Contract:
 *    - raf_com_cmd_register() may only be called before raf_com_cmd_start()
 *      (i.e. before raf_com_start()), so the handler table does not change
 *      while the task is running.
 *    - Topics to subscribe to are passed via the "subscribe function"
 *      registered by the MQTT module (Phase 3a). cmd does not include MQTT.
 *    - When RAF_EV_MQTT_CONNECTED is received, the cmd task resubscribes
 *      to all registered topics. This is important: subscriptions must be
 *      re-established on every reconnect.
 *
 *  Queue full -> command DROPPED (not blocked); this is intentional for
 *  v1.0. Dropping and logging incoming commands when busy is better than
 *  stalling the MQTT task.
 */

#ifndef RAF_COM_CMD_H_
#define RAF_COM_CMD_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include "raf_com_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RAF_COM_CMD_TOPIC_MAX    64
#define RAF_COM_CMD_DATA_MAX     256
#define RAF_COM_CMD_MAX_HANDLERS 8

typedef void (*raf_com_cmd_cb_t)(const char *topic,
                                 const char *data,
                                 size_t len,
                                 void *arg);

/** @brief Transport subscribe function (registered in Phase 3a). */
typedef esp_err_t (*raf_com_cmd_subscribe_fn_t)(const char *topic,
                                                int qos,
                                                void *ctx);

typedef struct {
    uint32_t received;      /* messages enqueued                  */
    uint32_t dispatched;    /* handlers invoked                   */
    uint32_t no_handler;    /* topics with no registered handler  */
    uint32_t dropped_full;  /* queue full, message dropped        */
    uint32_t rejected;      /* topic/data too long                */
    uint32_t handlers;      /* number of registered handlers      */
} raf_com_cmd_stats_t;

/** @brief Initialize table and subscribe to event bus. No queue or task yet. */
esp_err_t raf_com_cmd_init(const raf_com_cfg_t *cfg);

/** @brief Create queue and dispatcher task. Called by raf_com_start(). */
esp_err_t raf_com_cmd_start(void);

/** @brief Stop dispatcher task (max 1 second). */
esp_err_t raf_com_cmd_stop(void);

/** @brief Delete queue. Safe even if not initialized or started. */
esp_err_t raf_com_cmd_deinit(void);

/**
 * @brief Register a handler for one topic (exact match).
 *
 * STABILITY: STABLE (v1.x).
 *
 * @retval ESP_ERR_INVALID_STATE already started or not initialized
 * @retval ESP_ERR_NO_MEM        handler table full
 */
esp_err_t raf_com_cmd_register(const char *topic,
                               raf_com_cmd_cb_t cb,
                               void *arg);

/** @brief Register transport subscribe function. Called by 3a before start. */
esp_err_t raf_com_cmd_set_subscribe_fn(raf_com_cmd_subscribe_fn_t fn,
                                       void *ctx);

/**
 * @brief Copy MQTT message into queue. NON-BLOCKING. Called from MQTT handler.
 *
 * @retval ESP_ERR_INVALID_STATE queue not created yet
 * @retval ESP_ERR_INVALID_ARG   NULL pointer or length <= 0
 * @retval ESP_ERR_INVALID_SIZE  exceeds RAF_COM_CMD_TOPIC_MAX/DATA_MAX
 * @retval ESP_ERR_NO_MEM        queue full
 */
esp_err_t raf_com_cmd_queue_push(const char *topic, int topic_len,
                                 const char *data, int data_len);

/** @brief Statistics snapshot (safe from any task). */
raf_com_cmd_stats_t raf_com_cmd_get_stats(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_CMD_H_ */
