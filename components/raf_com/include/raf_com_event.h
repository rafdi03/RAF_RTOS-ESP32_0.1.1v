/*
 * raf_com_event.h
 *
 *  RAF Com - Event Bus (Phase 2a)
 *
 *  Design: B1 - ONE queue, ONE consumer task, subscribers invoked
 *  sequentially. This is intentional: simple, deterministic, sufficient for v1.0.
 *
 *  SUBSCRIBER RULES (MANDATORY - B1):
 *   1. Callbacks MUST NOT block:
 *        - no vTaskDelay / vTaskDelayUntil
 *        - no xQueueReceive / xSemaphoreTake with timeout > 0
 *        - no blocking I2C/SPI/UART, no direct MQTT publish
 *   2. Callbacks MUST NOT write to NVS or the filesystem.
 *   3. Target duration: < RAF_COM_EVENT_SLOW_CB_US (100 us). The framework
 *      measures each callback; violations are counted in
 *      stats.slow_callbacks and logged (rate-limited).
 *   4. A callback MUST ONLY: set a flag, xEventGroupSetBits, xQueueSend
 *      with timeout 0 to its own module queue, or update a counter.
 *   5. Heavy work (JSON, parsing, MQTT, LCD) is pushed to a module queue
 *      and processed in that module's task - not inside the callback.
 *
 *  CORRECT FLOW (WiFi example, Phase 2b):
 *    esp_wifi event handler (IDF task)
 *      -> raf_com_event_publish(RAF_EV_WIFI_DOWN, reason)   [non-blocking]
 *        -> event task
 *          -> netmgr subscriber: xEventGroupSetBits(...)    [< 100 us]
 *
 *  Subscribing is ONLY allowed before raf_com_start(). Once the event task
 *  is running, the subscriber table is treated as read-only (lock-free).
 */

#ifndef RAF_COM_EVENT_H_
#define RAF_COM_EVENT_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"

#include "raf_com_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================
 * Compile-time configuration (override with -D)
 * ============================================================ */
#ifndef RAF_COM_EVENT_QUEUE_DEPTH
#define RAF_COM_EVENT_QUEUE_DEPTH 64
#endif

/** Number of recent events stored for diagnostics (/diag/events). */
#ifndef RAF_COM_EVENT_RECENT_MAX
#define RAF_COM_EVENT_RECENT_MAX 256
#endif

#ifndef RAF_COM_EVENT_MAX_SUBSCRIBERS
#define RAF_COM_EVENT_MAX_SUBSCRIBERS 16
#endif

/** Subscriber callback duration limit (us). See rule B1. */
#ifndef RAF_COM_EVENT_SLOW_CB_US
#define RAF_COM_EVENT_SLOW_CB_US 100
#endif

#ifndef RAF_COM_EVENT_TASK_STACK
#define RAF_COM_EVENT_TASK_STACK 4096
#endif

/* ============================================================
 * Types
 * ============================================================ */
typedef struct {
    raf_com_event_t type;
    uint32_t        value;     /* numeric payload: reason/retry/error code */
    uint64_t        ts_us;     /* esp_timer_get_time() at publish time     */
    uint32_t        seq;       /* sequence number; gap = dropped event     */
} raf_com_event_msg_t;

typedef void (*raf_com_event_cb_t)(const raf_com_event_msg_t *ev, void *ctx);

typedef struct {
    uint32_t published;        /* total publishes accepted by bus      */
    uint32_t dispatched;       /* total events finished dispatching    */
    uint32_t queue_dropped;    /* publishes failed due to queue full   */
    uint32_t slow_callbacks;   /* callbacks exceeding SLOW_CB_US       */
    uint32_t queue_high_water; /* maximum queue occupancy observed     */
    uint32_t subscribers;      /* subscriber slots in use              */
    uint32_t queue_depth;      /* queue capacity                       */
} raf_com_event_stats_t;

/* ============================================================
 * Event bus lifecycle (called by raf_com.c)
 * ============================================================ */

/** Create queue and reset subscriber table. No task. Called by raf_com_init(). */
esp_err_t raf_com_event_init(void);

/** Create dispatcher task. Called by raf_com_start(). */
esp_err_t raf_com_event_start(void);

/** Stop dispatcher task. Called by raf_com_stop(). */
esp_err_t raf_com_event_stop(void);

/** Delete queue. Must only be called after event_stop(). */
esp_err_t raf_com_event_deinit(void);

/* ============================================================
 * Application API
 * ============================================================ */

/**
 * @brief Register a subscriber. ONLY before raf_com_start().
 *
 * STABILITY: EXTENDED (v1.x).
 *
 * One slot per call; the same event may have multiple subscribers
 * (invoked sequentially in registration order).
 *
 * @retval ESP_OK                registered
 * @retval ESP_ERR_INVALID_ARG   cb is NULL or invalid type
 * @retval ESP_ERR_INVALID_STATE bus not initialized, or already RUNNING
 * @retval ESP_ERR_NO_MEM        subscriber table full
 */
esp_err_t raf_com_event_subscribe(raf_com_event_t type,
                                  raf_com_event_cb_t cb,
                                  void *ctx);

/**
 * @brief Publish event (task context). NON-BLOCKING.
 *
 * Queue full -> event dropped, returns ESP_ERR_NO_MEM; sender is NEVER
 * blocked (R3). Event is still recorded in the diagnostic ring buffer.
 *
 * @retval ESP_ERR_INVALID_STATE bus not RUNNING (state contract)
 */
esp_err_t raf_com_event_publish(raf_com_event_t type, uint32_t value);

/**
 * @brief Publish event from ISR. NON-BLOCKING.
 *
 * @param pxWoken Optional (may be NULL); set to pdTRUE if yield needed after ISR.
 */
esp_err_t raf_com_event_publish_isr(raf_com_event_t type,
                                    uint32_t value,
                                    BaseType_t *pxWoken);

/** Copy up to @p max recent events (oldest -> newest). Returns count. */
size_t raf_com_event_recent(raf_com_event_msg_t *out, size_t max);

/** Log last 16 events (for quick diagnostics / /diag/events foundation). */
void raf_com_event_dump_recent(void);

/** Statistics snapshot. Returns false if bus is not initialized. */
bool raf_com_event_get_stats(raf_com_event_stats_t *out);

/** True if the dispatcher task is running. */
bool raf_com_event_is_running(void);

/** Event name for logs ("WIFI_DOWN", etc.). */
const char *raf_com_event_name(raf_com_event_t type);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_EVENT_H_ */
