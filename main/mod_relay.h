/*
 * mod_relay.h
 *
 *  Fase 4 - Modul Relay Tunggal (GPIO 4, active-high)
 */

#ifndef MAIN_MOD_RELAY_H_
#define MAIN_MOD_RELAY_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool     on;
    uint32_t change_count;
    char     last_source[16];
} mod_relay_status_t;

esp_err_t mod_relay_init(void);
void      mod_relay_task(void *arg);

/** @brief Ubah state relay secara thread-safe dan publish state baru. */
void      mod_relay_set(bool on, const char *source);
void      mod_relay_toggle(const char *source);
bool      mod_relay_is_on(void);
bool      mod_relay_is_healthy(void);
mod_relay_status_t mod_relay_get_status(void);

#ifdef __cplusplus
}
#endif

#endif /* MAIN_MOD_RELAY_H_ */
