/*
 * raf_com_netmgr.h
 *
 *  RAF Com - Network Manager (Phase 2c)
 *
 *  SOLE OWNER of connection state (R4). Only netmgr may:
 *    - call esp_wifi_connect()
 *    - track retries and backoff
 *    - determine when the device is considered online
 *
 *  Other modules (MQTT, health, LCD) only read state via
 *  raf_com_netmgr_is_online() or raf_com_netmgr_get_status(), and
 *  react to RAF_EV_NET_UP / RAF_EV_NET_DOWN events.
 *
 *  State machine:
 *
 *      IDLE --(WIFI_STARTED)--> CONNECTING --(WIFI_UP)--> ONLINE
 *                                   |                       |
 *                                   | timeout 15 s          | WIFI_DOWN
 *                                   v                       v
 *                                BACKOFF <------------------+
 *                                   |
 *                                   | backoff elapsed
 *                                   +--> CONNECTING
 *
 *  Backoff: retry_delay_ms (config) x 2 per failure, up to 60 s max.
 *  retry_max is only for log warnings; the device KEEPS retrying so it
 *  can self-recover after a prolonged router outage (soak test scenario).
 */

#ifndef RAF_COM_NETMGR_H_
#define RAF_COM_NETMGR_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "raf_com_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    RAF_NET_IDLE = 0,
    RAF_NET_CONNECTING,
    RAF_NET_ONLINE,
    RAF_NET_BACKOFF,
} raf_com_net_state_t;

/**
 * @brief Internal netmgr connection status snapshot.
 *
 * STABILITY: INTERNAL. Detailed fields may change; applications should
 * prefer raf_com_netmgr_is_online() or raf_com_get_status().
 */
typedef struct {
    raf_com_net_state_t state;
    uint32_t            state_since_ms;
    uint32_t            retry_count;   /* attempts since last ONLINE    */
    uint32_t            backoff_ms;    /* currently active backoff      */
    int32_t             last_reason;   /* last WIFI_DOWN reason         */
    bool                online;
} raf_com_netmgr_status_t;

/**
 * @brief Create event group and subscribe to event bus. NO task.
 *
 * Called by raf_com_init() because subscribing is only allowed before the
 * bus starts. If WiFi is disabled in config, this is a no-op.
 */
esp_err_t raf_com_netmgr_init(const raf_com_cfg_t *cfg);

/** @brief Create state machine task. Called by raf_com_start(). */
esp_err_t raf_com_netmgr_start(void);

/** @brief Stop task (max 1 second). Safe to call even if not started. */
esp_err_t raf_com_netmgr_stop(void);

/** @brief Delete event group. Called after event bus stops. */
esp_err_t raf_com_netmgr_deinit(void);

/** @brief True when IP address is acquired and connection is active. */
bool raf_com_netmgr_is_online(void);

/** @brief Status snapshot (safe from any task). */
raf_com_netmgr_status_t raf_com_netmgr_get_status(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_NETMGR_H_ */
