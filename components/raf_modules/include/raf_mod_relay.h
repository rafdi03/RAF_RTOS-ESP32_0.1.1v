/*
 * raf_mod_relay.h
 *
 *  RAF Modules - Generic Relay Device Driver (Handle-Based, Layer 2 BSP/Driver)
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#ifndef RAF_MOD_RELAY_H_
#define RAF_MOD_RELAY_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int pin;
    int active_level;
} raf_relay_cfg_t;

typedef struct {
    bool     on;
    uint32_t change_count;
    char     last_source[16];
} raf_relay_status_t;

typedef struct {
    raf_relay_cfg_t cfg;
    bool            configured;
    bool            initialized;
    bool            on;
    uint32_t        change_count;
    char            last_source[16];
    void           *lock;
} raf_relay_t;

esp_err_t          raf_relay_configure(raf_relay_t *dev,
                                       const raf_relay_cfg_t *cfg);
esp_err_t          raf_relay_init(raf_relay_t *dev);
esp_err_t          raf_relay_deinit(raf_relay_t *dev);
esp_err_t          raf_relay_set(raf_relay_t *dev, bool on, const char *source);
esp_err_t          raf_relay_toggle(raf_relay_t *dev, const char *source);
bool               raf_relay_read(const raf_relay_t *dev);
bool               raf_relay_is_healthy(const raf_relay_t *dev);
raf_relay_status_t raf_relay_get_status(const raf_relay_t *dev);

#ifdef __cplusplus
}
#endif

#endif /* RAF_MOD_RELAY_H_ */
