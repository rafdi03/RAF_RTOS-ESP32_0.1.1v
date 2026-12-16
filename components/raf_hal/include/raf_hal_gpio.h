/*
 * raf_hal_gpio.h
 *
 *  RAF HAL - GPIO and Interrupt Dispatcher Abstraction
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#ifndef RAF_HAL_GPIO_H_
#define RAF_HAL_GPIO_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    RAF_HAL_GPIO_INPUT  = 0,
    RAF_HAL_GPIO_OUTPUT = 1,
} raf_hal_gpio_mode_t;

typedef enum {
    RAF_HAL_GPIO_EDGE_NONE    = 0,
    RAF_HAL_GPIO_EDGE_POSEDGE = 1,
    RAF_HAL_GPIO_EDGE_NEGEDGE = 2,
    RAF_HAL_GPIO_EDGE_ANYEDGE = 3,
} raf_hal_gpio_edge_t;

typedef void (*raf_hal_gpio_isr_cb_t)(int pin, int level,
                                      uint64_t ts_us, void *ctx);

esp_err_t raf_hal_gpio_config(int pin, raf_hal_gpio_mode_t mode,
                              bool pullup, bool pulldown);
esp_err_t raf_hal_gpio_write(int pin, int level);
int       raf_hal_gpio_read(int pin);

esp_err_t raf_hal_gpio_isr_init(void);
esp_err_t raf_hal_gpio_isr_attach(int pin,
                                  raf_hal_gpio_edge_t edge,
                                  bool pullup,
                                  bool pulldown,
                                  raf_hal_gpio_isr_cb_t cb,
                                  void *ctx);
esp_err_t raf_hal_gpio_isr_detach(int pin);

#ifdef __cplusplus
}
#endif

#endif /* RAF_HAL_GPIO_H_ */
