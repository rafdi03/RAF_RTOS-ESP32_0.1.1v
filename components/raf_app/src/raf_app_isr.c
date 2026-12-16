/*
 * raf_app_isr.c
 *
 *  RAF App - GPIO Interrupt Dispatcher (Delegated to Layer 1 HAL)
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#include "raf_app_isr.h"

#include "raf_hal_gpio.h"

static raf_hal_gpio_edge_t map_edge(raf_app_isr_edge_t edge)
{
    if (edge == RAF_ISR_POSEDGE) {
        return RAF_HAL_GPIO_EDGE_POSEDGE;
    }
    if (edge == RAF_ISR_NEGEDGE) {
        return RAF_HAL_GPIO_EDGE_NEGEDGE;
    }
    return RAF_HAL_GPIO_EDGE_ANYEDGE;
}

esp_err_t raf_app_isr_init(void)
{
    return raf_hal_gpio_isr_init();
}

esp_err_t raf_app_isr_attach(int gpio_num,
                             raf_app_isr_edge_t edge,
                             bool pullup,
                             bool pulldown,
                             raf_app_isr_cb_t cb,
                             void *ctx)
{
    return raf_hal_gpio_isr_attach(gpio_num, map_edge(edge),
                                   pullup, pulldown, cb, ctx);
}

esp_err_t raf_app_isr_detach(int gpio_num)
{
    return raf_hal_gpio_isr_detach(gpio_num);
}
