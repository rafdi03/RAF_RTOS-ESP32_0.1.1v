/*
 * raf_app_isr.h
 *
 *  RAF App - GPIO Interrupt Helper (Aman RTOS)
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 *
 *  ISR mengirim event ke queue bounded (xQueueSendFromISR, Rule R9);
 *  task "raf_isr" mengeksekusi callback user di konteks task.
 */

#ifndef RAF_APP_ISR_H_
#define RAF_APP_ISR_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    RAF_ISR_POSEDGE = 1,
    RAF_ISR_NEGEDGE = 2,
    RAF_ISR_ANYEDGE = 3,
} raf_app_isr_edge_t;

typedef void (*raf_app_isr_cb_t)(int gpio_num, int level,
                                 uint64_t ts_us, void *ctx);

esp_err_t raf_app_isr_init(void);

/**
 * @brief Pasang GPIO interrupt dengan callback di konteks task (aman RTOS).
 *
 * STABILITY: EXTENDED (v1.x).
 */
esp_err_t raf_app_isr_attach(int gpio_num,
                             raf_app_isr_edge_t edge,
                             bool pullup,
                             bool pulldown,
                             raf_app_isr_cb_t cb,
                             void *ctx);

esp_err_t raf_app_isr_detach(int gpio_num);

#ifdef __cplusplus
}
#endif

#endif /* RAF_APP_ISR_H_ */
