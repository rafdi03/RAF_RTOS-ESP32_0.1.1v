/*
 * raf_com_types.h
 *
 *  RAF Com - Public Types & Configuration
 *
 *  IMPORTANT: this file MUST NOT include app_config.h.
 *  The application populates raf_com_cfg_t; the framework stays generic.
 *
 *  ============================================================
 *  STATE CONTRACT (read before writing application modules)
 *  ============================================================
 *  UNINITIALIZED -> INITIALIZED -> RUNNING -> STOPPED
 *                       |             |
 *                       +-> ERROR <---+   (internal failure only)
 *
 *  - raf_com_init()  : UNINITIALIZED -> INITIALIZED. Invalid config does
 *                      NOT change state (stays UNINITIALIZED), so the
 *                      caller can fix config and retry.
 *  - raf_com_start() : INITIALIZED -> RUNNING. Starts event bus, WiFi
 *                      driver (Phase 2b), then netmgr (Phase 2c). Driver
 *                      start failure does NOT change state: it stays
 *                      INITIALIZED and may be retried.
 *  - raf_com_stop()  : RUNNING/INITIALIZED -> STOPPED. Terminal in v1.0;
 *                      init after STOPPED returns ESP_ERR_INVALID_STATE.
 *
 *  MANDATORY RULE:
 *  All communication functions (publish, subscribe, command register,
 *  MQTT publish) MUST return ESP_ERR_INVALID_STATE if state is not
 *  RUNNING. This prevents application modules from "succeeding" on
 *  publish before raf_com has started.
 */

#ifndef RAF_COM_TYPES_H_
#define RAF_COM_TYPES_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================
 * State
 * ============================================================ */
typedef enum {
    RAF_COM_STATE_UNINITIALIZED = 0,
    RAF_COM_STATE_INITIALIZED,     /* config accepted, event bus ready    */
    RAF_COM_STATE_RUNNING,         /* event bus + services running        */
    RAF_COM_STATE_STOPPED,         /* terminal in v1.0                    */
    RAF_COM_STATE_ERROR,           /* internal failure (mutex/queue)      */
} raf_com_state_t;

/* ============================================================
 * Events - used by event bus (Phase 2a)
 *
 * RAF_EV_MAX is an internal sentinel (stop task), not a public event.
 * ============================================================ */
typedef enum {
    RAF_EV_WIFI_STARTED = 0,   /* STA driver ready, netmgr may connect  */
    RAF_EV_WIFI_UP,
    RAF_EV_WIFI_DOWN,
    RAF_EV_NET_UP,
    RAF_EV_NET_DOWN,
    RAF_EV_MQTT_CONNECTED,
    RAF_EV_MQTT_DISCONNECTED,
    RAF_EV_MQTT_PUBLISH_FAILED,
    RAF_EV_BUFFER_FULL,
    RAF_EV_CMD_RECEIVED,
    RAF_EV_HEALTH_WARN,
    RAF_EV_MAX,
} raf_com_event_t;

/* ============================================================
 * Configuration - populated by main.c from app_config.h
 * ============================================================ */
typedef struct {
    bool        enabled;       /* false = entire raf_com disabled */
    const char *device_id;
    const char *device_model;
    const char *fw_version;

    struct {
        bool        enabled;       /* false = WiFi disabled (e.g. QEMU test) */
        const char *ssid;
        const char *password;      /* may be "" for open AP */
        int         retry_max;     /* log warning threshold; keeps retrying */
        int         retry_delay_ms;/* initial backoff, doubled up to 60 s */
    } wifi;

    struct {
        bool        enabled;
        const char *uri;           /* mqtt://host:port or mqtts:// */
        const char *user;          /* may be "" */
        const char *pass;          /* may be "" */
        int         keepalive_s;
        const char *lwt_topic;
        const char *lwt_online;
        const char *lwt_offline;
    } mqtt;

    struct {
        size_t      buffer_bytes;
        uint32_t    ttl_ms;
        int         cmd_queue_depth;
    } buffer;

    struct {
        bool        enabled;
        const char *topic;      /* snapshot publish topic */
        int         qos;        /* publish QoS */
        uint32_t    period_ms;  /* task interval */
        uint32_t    warn_heap_bytes; /* heap warning threshold */
    } health;

    struct {
        bool        enabled;
        int         port_num;
        int         tx_pin;
        int         rx_pin;
        int         baud;
    } uart;

    struct {
        bool        enabled;
        int         tx_pin;
        int         rx_pin;
        uint32_t    bitrate_kbps;
        uint32_t    tx_id;
        uint32_t    rx_id;
    } can;
} raf_com_cfg_t;

/* ============================================================
 * Status snapshot - for troubleshooting & HTTP /status
 *
 * STABILITY: EXTENDED (v1.x). New fields may only be appended at the end;
 * do not access fields via raw offset/index.
 * ============================================================ */
typedef struct {
    raf_com_state_t state;
    char            device_id[32];
    char            fw_version[16];

    uint32_t        uptime_s;
    bool            wifi_connected;
    bool            mqtt_connected;

    uint32_t        buffer_count;
    uint32_t        last_error;
    uint64_t        last_error_ts;
} raf_com_status_t;

/* ============================================================
 * Lifecycle
 * ============================================================ */

/**
 * @brief Validate and store configuration, prepare event bus (queue).
 *
 * STABILITY: STABLE (v1.x).
 *
 * Idempotent-safe: second call returns ESP_ERR_INVALID_STATE.
 * Invalid config -> ESP_ERR_INVALID_ARG and state REMAINS UNINITIALIZED.
 * Strings in cfg only have their pointers copied, so they must remain valid
 * for the application lifetime (string literals from app_config.h are safe).
 */
esp_err_t raf_com_init(const raf_com_cfg_t *cfg);

/**
 * @brief INITIALIZED -> RUNNING (start event bus and services).
 *
 * STABILITY: STABLE (v1.x).
 */
esp_err_t raf_com_start(void);

/**
 * @brief RUNNING/INITIALIZED -> STOPPED.
 *
 * STABILITY: STABLE (v1.x).
 *
 * Intentionally INDEPENDENT from raf_stop() in raf_core: no mutual
 * lifecycle dependency. STOPPED is terminal in v1.0.
 */
esp_err_t raf_com_stop(void);

/** @brief Current state (safe from any task). STABILITY: STABLE (v1.x). */
raf_com_state_t raf_com_get_state(void);

/** @brief Status snapshot (safe to call anytime). STABILITY: EXTENDED (v1.x). */
raf_com_status_t raf_com_get_status(void);

/**
 * @brief Active configuration - READ-ONLY.
 *
 * Returns NULL if uninitialized or in error state. Do not retain this pointer
 * for modification; use raf_com_get_config_copy() if a copy is needed.
 */
const raf_com_cfg_t *raf_com_get_config(void);

/**
 * @brief Copy active configuration into *out.
 *
 * @retval ESP_OK                valid copy
 * @retval ESP_ERR_INVALID_ARG   out == NULL
 * @retval ESP_ERR_INVALID_STATE not initialized / error / stopped
 */
esp_err_t raf_com_get_config_copy(raf_com_cfg_t *out);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_TYPES_H_ */
