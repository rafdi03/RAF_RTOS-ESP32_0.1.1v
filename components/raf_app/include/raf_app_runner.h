/*
 * raf_app_runner.h
 *
 *  RAF App - Generic Framework Application Engine API (Layer 4 Core)
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 *
 *  Generic: does not depend on example hardware drivers (relay/imu/lcd).
 *  The user only needs to register their module table via raf_app_cfg_t.
 */

#ifndef RAF_APP_RUNNER_H_
#define RAF_APP_RUNNER_H_

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include "raf_com.h"
#include "raf_core.h"

#ifdef __cplusplus
extern "C" {
#endif

struct raf_module_s;

typedef enum {
    RAF_APP_STATE_BOOT = 0,
    RAF_APP_STATE_NORMAL,
    RAF_APP_STATE_ALARM,
    RAF_APP_STATE_DEGRADED,
} raf_app_state_t;

typedef struct {
    raf_com_cfg_t              com;
    const struct raf_module_s *modules;
    size_t                     module_count;
    raf_com_link_rx_cb_t       link_rx_cb;
    void                      *link_rx_ctx;
} raf_app_cfg_t;

/**
 * @brief Run the entire framework boot sequence, user modules, and tasks.
 *
 * STABILITY: EXTENDED (v1.x).
 */
esp_err_t raf_app_boot(const raf_app_cfg_t *cfg);

/**
 * @brief Get a read-only pointer to the active application configuration.
 */
const raf_app_cfg_t *raf_app_get_config(void);

/**
 * @brief Print a summary of the active configuration (Com, WiFi, MQTT, UART, CAN, Health).
 */
void raf_app_print_config(void);

/**
 * @brief Set the application state machine (BOOT, NORMAL, ALARM, DEGRADED).
 */
void raf_app_set_state(raf_app_state_t st);

/**
 * @brief Get the current application state machine state.
 */
raf_app_state_t raf_app_get_state(void);

/**
 * @brief Convert an application state to a human-readable string.
 */
const char *raf_app_state_name(raf_app_state_t st);

#ifdef __cplusplus
}
#endif

#endif /* RAF_APP_RUNNER_H_ */
