/*
 * raf_com_buffer.h
 *
 *  RAF Com - Offline Buffer (Phase 3b)
 *
 *  Goal: prevent data sent while offline from being lost. The buffer is
 *  bounded so RAM does not grow without limit:
 *    - capacity is calculated from cfg->buffer.buffer_bytes on init
 *    - queue full           -> OLDEST item dropped (FIFO), RAF_EV_BUFFER_FULL event
 *    - item too long        -> rejected, RAF_EV_BUFFER_FULL event
 *    - item older than cfg->buffer.ttl_ms -> dropped on flush
 *
 *  The buffer does NOT know what MQTT is. It calls a "sink" registered by
 *  the transport module (Phase 3a: raf_com_mqtt.c). This allows 3b to be
 *  built and tested before 3a exists, and avoids circular dependencies.
 *
 *  The sink is invoked from the buffer task ("raf_buf"), not from the task
 *  calling raf_com_buffer_push(). The sink may perform brief network
 *  operations, but MUST NOT block for long (target < 50 ms); if it fails,
 *  the buffer retries 500 ms later.
 *
 *  RAF_EV_BUFFER_FULL event values:
 *    1 = overflow (oldest item dropped)
 *    2 = payload too long (rejected)
 *    3 = TTL expired (dropped on flush)
 */

#ifndef RAF_COM_BUFFER_H_
#define RAF_COM_BUFFER_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include "raf_com_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RAF_COM_BUF_TOPIC_MAX 64
#define RAF_COM_BUF_DATA_MAX  192

/**
 * @brief Transport function called during flush.
 *
 * @return ESP_OK item sent and may be removed from queue.
 *         Any error -> keep item and retry later.
 */
typedef esp_err_t (*raf_com_buffer_sink_t)(const char *topic,
                                           const char *data,
                                           int len,
                                           int qos,
                                           void *ctx);

typedef struct {
    uint32_t pushed;            /* total pushes accepted           */
    uint32_t sent;              /* total items successfully sent   */
    uint32_t dropped_overflow;  /* items dropped due to queue full */
    uint32_t dropped_ttl;       /* items dropped due to TTL expiry */
    uint32_t rejected;          /* topic/data too long             */
    uint32_t count;             /* queue depth at snapshot         */
    uint32_t capacity;          /* entry capacity                  */
} raf_com_buffer_stats_t;

/** @brief Create queue. No task. Called by raf_com_init(). */
esp_err_t raf_com_buffer_init(const raf_com_cfg_t *cfg);

/** @brief Create flush task. Called by raf_com_start(). */
esp_err_t raf_com_buffer_start(void);

/** @brief Stop flush task (max 1 second). */
esp_err_t raf_com_buffer_stop(void);

/** @brief Delete queue and semaphore. Safe even if not initialized. */
esp_err_t raf_com_buffer_deinit(void);

/** @brief Register transport sink. May be called before or after start. */
esp_err_t raf_com_buffer_set_sink(raf_com_buffer_sink_t sink, void *ctx);

/**
 * @brief Push item into buffer. NON-BLOCKING.
 *
 * @retval ESP_ERR_INVALID_STATE buffer not initialized
 * @retval ESP_ERR_INVALID_ARG   topic or data is NULL
 * @retval ESP_ERR_INVALID_SIZE  topic or data exceeds limit
 * @retval ESP_ERR_NO_MEM        queue full and new item also failed to enqueue
 */
esp_err_t raf_com_buffer_push(const char *topic, const char *data, int qos);

/** @brief Wake up flush task immediately (e.g., after MQTT connect). */
void raf_com_buffer_kick_flush(void);

size_t raf_com_buffer_count(void);
size_t raf_com_buffer_capacity(void);

/** @brief Statistics snapshot (safe from any task). */
raf_com_buffer_stats_t raf_com_buffer_get_stats(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_BUFFER_H_ */
