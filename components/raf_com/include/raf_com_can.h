/*
 * raf_com_can.h
 *
 *  RAF Com - Non-Blocking CAN Bus (TWAI) Communication
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#ifndef RAF_COM_CAN_H_
#define RAF_COM_CAN_H_

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

#include "raf_com_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*raf_com_can_rx_cb_t)(const char *line, void *ctx);

esp_err_t raf_com_can_init(const raf_com_cfg_t *cfg);
esp_err_t raf_com_can_start(void);
esp_err_t raf_com_can_stop(void);
esp_err_t raf_com_can_deinit(void);

/**
 * @brief Daftarkan callback untuk setiap frame/baris RX CAN.
 *
 * STABILITY: EXTENDED (v1.x).
 */
esp_err_t raf_com_can_set_rx_cb(raf_com_can_rx_cb_t cb, void *ctx);

/**
 * @brief Kirim string null-terminated ke CAN Bus (segmentasi 8 byte/frame).
 *
 * STABILITY: EXTENDED (v1.x).
 */
esp_err_t raf_com_can_write_str(const char *str);

/**
 * @brief true bila driver TWAI aktif dan status bus TWAI_STATE_RUNNING.
 */
bool raf_com_can_is_healthy(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_CAN_H_ */
