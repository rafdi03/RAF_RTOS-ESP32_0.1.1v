/*
 * raf_mod_relay.h
 *
 *  RAF Modules - Generic Single Relay (GPIO Output)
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
    int         pin;
    int         active_level;
    const char *topic_state;
    const char *topic_cmd;
} raf_mod_relay_cfg_t;

typedef struct {
    bool     on;
    uint32_t change_count;
    char     last_source[16];
} raf_mod_relay_status_t;

esp_err_t raf_mod_relay_configure(const raf_mod_relay_cfg_t *cfg);
esp_err_t raf_mod_relay_init(void);
void      raf_mod_relay_task(void *arg);

void      raf_mod_relay_set(bool on, const char *source);
void      raf_mod_relay_toggle(const char *source);
bool      raf_mod_relay_is_on(void);
bool      raf_mod_relay_is_healthy(void);
raf_mod_relay_status_t raf_mod_relay_get_status(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_MOD_RELAY_H_ */
