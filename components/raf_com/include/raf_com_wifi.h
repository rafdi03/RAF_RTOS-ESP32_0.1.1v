/*
 * raf_com_wifi.h
 *
 *  RAF Com - WiFi STA (Phase 2b)
 *
 *  SEPARATION OF RESPONSIBILITIES (R1 + R4):
 *    - This module ONLY manages the WiFi driver: init, start, stop, and
 *      translating IDF events into event bus messages.
 *    - The event handler here MUST NOT call esp_wifi_connect(), count
 *      retries, or perform I/O. Its sole job is raf_com_event_publish()
 *      (non-blocking, see B1).
 *    - All reconnect decisions (retries, backoff) belong to raf_com_netmgr.
 *
 *  Why this design:
 *    The WiFi event handler runs in the high-priority IDF task. Putting
 *    retry logic or blocking calls inside it stalls the entire network
 *    stack. By only publishing events, the handler finishes in microseconds
 *    and netmgr is free to schedule reconnects.
 *
 *  Flow:
 *    raf_com_init()  -> raf_com_wifi_init()   driver ready, NOT connected yet
 *    raf_com_start() -> raf_com_wifi_start()  driver active
 *                       WIFI_EVENT_STA_START -> publish RAF_EV_WIFI_STARTED
 *                       GOT_IP               -> publish RAF_EV_WIFI_UP
 *                       STA_DISCONNECTED     -> publish RAF_EV_WIFI_DOWN
 */

#ifndef RAF_COM_WIFI_H_
#define RAF_COM_WIFI_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "raf_com_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool     initialized;             /* driver initialized             */
    bool     started;                 /* esp_wifi_start() succeeded     */
    bool     connected;               /* IP acquired (ready for use)    */
    int8_t   rssi;                    /* dBm; 0 when disconnected       */
    uint32_t connect_count;           /* GOT_IP count since boot        */
    uint32_t disconnect_count;        /* STA_DISCONNECTED count         */
    int32_t  last_disconnect_reason;  /* last wifi_err_reason_t         */
} raf_com_wifi_status_t;

/**
 * @brief Prepare NVS, netif, event loop, WiFi driver, and event handlers.
 *
 * Does not connect yet. Also returns ESP_OK when cfg->wifi.enabled == false
 * (module intentionally disabled).
 *
 * @retval ESP_ERR_INVALID_ARG   cfg NULL / empty SSID / string too long
 * @retval ESP_ERR_INVALID_STATE already initialized
 */
esp_err_t raf_com_wifi_init(const raf_com_cfg_t *cfg);

/** @brief Call esp_wifi_start(). Initial connect is triggered by netmgr. */
esp_err_t raf_com_wifi_start(void);

/** @brief Disconnect + esp_wifi_stop(). Safe to call even if not started. */
esp_err_t raf_com_wifi_stop(void);

/** @brief Tear down driver and netif. Called by raf_com_stop() after bus stops. */
esp_err_t raf_com_wifi_deinit(void);

bool raf_com_wifi_is_started(void);

/** @brief Status snapshot (safe from any task). */
raf_com_wifi_status_t raf_com_wifi_get_status(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_WIFI_H_ */
