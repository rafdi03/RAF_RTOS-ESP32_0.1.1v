/*
 * raf_hal_ble.h
 *
 *  RAF HAL - Bluetooth Low Energy (NimBLE NUS) Hardware Abstraction
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#ifndef RAF_HAL_BLE_H_
#define RAF_HAL_BLE_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*raf_hal_ble_rx_cb_t)(const uint8_t *data, size_t len, void *ctx);

esp_err_t raf_hal_ble_init(const char *device_name,
                           raf_hal_ble_rx_cb_t rx_cb,
                           void *ctx);
esp_err_t raf_hal_ble_deinit(void);
esp_err_t raf_hal_ble_notify(const uint8_t *data, size_t len);
bool      raf_hal_ble_is_connected(void);
bool      raf_hal_ble_is_notify_enabled(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_HAL_BLE_H_ */
