/*
 * raf_ble.h
 *
 *  RAF BLE - Non-Blocking Bluetooth Low Energy Service (Layer 3)
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 *
 *  TX memakai ring buffer (raf_rb_t) + task pengirim terpisah sehingga
 *  tidak pernah memblokir sensor/task lain.
 */

#ifndef RAF_BLE_H_
#define RAF_BLE_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *device_name;
    size_t      tx_ringbuf_bytes; /* default 2048 */
} raf_ble_cfg_t;

typedef struct {
    bool     healthy;
    bool     connected;
    bool     notify_enabled;
    uint32_t tx_queued;
    uint32_t tx_sent;
    uint32_t tx_dropped;
    uint32_t rx_packets;
} raf_ble_stats_t;

typedef void (*raf_ble_rx_cb_t)(const char *line, void *ctx);

esp_err_t       raf_ble_init(const raf_ble_cfg_t *cfg);
esp_err_t       raf_ble_start(void);
esp_err_t       raf_ble_stop(void);
esp_err_t       raf_ble_deinit(void);

esp_err_t       raf_ble_set_rx_cb(raf_ble_rx_cb_t cb, void *ctx);
esp_err_t       raf_ble_send(const char *str);
bool            raf_ble_is_connected(void);
bool            raf_ble_is_healthy(void);
raf_ble_stats_t raf_ble_get_stats(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_BLE_H_ */
