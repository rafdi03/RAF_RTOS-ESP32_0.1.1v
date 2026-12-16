/*
 * raf_hal_i2c.h
 *
 *  RAF HAL - Shared I2C Master Bus and Device Handle Abstraction
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#ifndef RAF_HAL_I2C_H_
#define RAF_HAL_I2C_H_

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RAF_HAL_I2C_PORT_0 0
#define RAF_HAL_I2C_PORT_1 1

typedef struct raf_hal_i2c_dev *raf_hal_i2c_dev_t;

typedef struct {
    int      port;
    int      sda_pin;
    int      scl_pin;
    uint8_t  addr;
    uint32_t clk_hz;
} raf_hal_i2c_cfg_t;

esp_err_t raf_hal_i2c_dev_init(const raf_hal_i2c_cfg_t *cfg,
                               raf_hal_i2c_dev_t *out_dev);
esp_err_t raf_hal_i2c_dev_deinit(raf_hal_i2c_dev_t dev);
esp_err_t raf_hal_i2c_write(raf_hal_i2c_dev_t dev, const uint8_t *data,
                            size_t len, uint32_t timeout_ms);
esp_err_t raf_hal_i2c_write_read(raf_hal_i2c_dev_t dev,
                                 const uint8_t *tx, size_t tx_len,
                                 uint8_t *rx, size_t rx_len,
                                 uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif /* RAF_HAL_I2C_H_ */
