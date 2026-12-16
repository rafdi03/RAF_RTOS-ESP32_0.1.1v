/*
 * raf_hal_can.h
 *
 *  RAF HAL - CAN Bus (TWAI) Hardware Abstraction
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#ifndef RAF_HAL_CAN_H_
#define RAF_HAL_CAN_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t id;
    uint8_t  len;
    uint8_t  data[8];
} raf_hal_can_frame_t;

typedef struct {
    int      tx_pin;
    int      rx_pin;
    uint32_t bitrate_kbps;
    uint32_t tx_queue_depth;
    size_t   rx_queue_len;
} raf_hal_can_cfg_t;

esp_err_t raf_hal_can_init(const raf_hal_can_cfg_t *cfg);
esp_err_t raf_hal_can_deinit(void);
esp_err_t raf_hal_can_receive(raf_hal_can_frame_t *out, uint32_t timeout_ms);
esp_err_t raf_hal_can_transmit(const raf_hal_can_frame_t *frame,
                               uint32_t timeout_ms);
bool      raf_hal_can_is_bus_ok(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_HAL_CAN_H_ */
