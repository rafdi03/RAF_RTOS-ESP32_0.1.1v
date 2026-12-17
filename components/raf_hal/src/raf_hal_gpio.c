/*
 * raf_hal_gpio.c
 *
 *  RAF HAL - ESP32 GPIO & Interrupt Dispatcher Implementation
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#include "raf_hal_gpio.h"

#include <string.h>

#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "RAF_HAL_GPIO";

#define HAL_ISR_MAX_SLOTS   8
#define HAL_ISR_QUEUE_DEPTH 32
#define HAL_ISR_TASK_STACK  3072

typedef struct {
    bool                  used;
    int                   pin;
    raf_hal_gpio_isr_cb_t cb;
    void                 *ctx;
} hal_isr_slot_t;

typedef struct {
    uint8_t  slot_idx;
    int      pin;
    int      level;
    uint64_t ts_us;
} hal_isr_event_t;

static hal_isr_slot_t s_slots[HAL_ISR_MAX_SLOTS];
static QueueHandle_t  s_queue = NULL;
static bool           s_service_installed = false;
static bool           s_isr_initialized = false;

esp_err_t raf_hal_gpio_config(int pin, raf_hal_gpio_mode_t mode,
                              bool pullup, bool pulldown)
{
    if (pin < 0) {
        return ESP_ERR_INVALID_ARG;
    }

    const gpio_config_t io = {
        .pin_bit_mask = (1ULL << pin),
        .mode         = (mode == RAF_HAL_GPIO_OUTPUT)
                            ? GPIO_MODE_OUTPUT : GPIO_MODE_INPUT,
        .pull_up_en   = pullup ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        .pull_down_en = pulldown ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    return gpio_config(&io);
}

esp_err_t raf_hal_gpio_write(int pin, int level)
{
    if (pin < 0) {
        return ESP_ERR_INVALID_ARG;
    }
    return gpio_set_level((gpio_num_t)pin, level ? 1 : 0);
}

int raf_hal_gpio_read(int pin)
{
    if (pin < 0) {
        return 0;
    }
    return gpio_get_level((gpio_num_t)pin);
}

static void IRAM_ATTR gpio_isr_trampoline(void *arg)
{
    const uint8_t idx = (uint8_t)(uintptr_t)arg;
    if (idx >= HAL_ISR_MAX_SLOTS || s_queue == NULL) {
        return;
    }

    const hal_isr_event_t ev = {
        .slot_idx = idx,
        .pin      = s_slots[idx].pin,
        .level    = gpio_get_level((gpio_num_t)s_slots[idx].pin),
        .ts_us    = (uint64_t)esp_timer_get_time(),
    };

    BaseType_t woken = pdFALSE;
    (void)xQueueSendFromISR(s_queue, &ev, &woken);
    if (woken == pdTRUE) {
        portYIELD_FROM_ISR();
    }
}

static void hal_isr_dispatch_task(void *arg)
{
    (void)arg;
    hal_isr_event_t ev;

    while (1) {
        if (xQueueReceive(s_queue, &ev, portMAX_DELAY) == pdTRUE) {
            if (ev.slot_idx < HAL_ISR_MAX_SLOTS && s_slots[ev.slot_idx].used &&
                s_slots[ev.slot_idx].cb != NULL) {
                s_slots[ev.slot_idx].cb(ev.pin, ev.level, ev.ts_us,
                                        s_slots[ev.slot_idx].ctx);
            }
        }
    }
}

esp_err_t raf_hal_gpio_isr_init(void)
{
    if (s_isr_initialized) {
        return ESP_OK;
    }

    memset(s_slots, 0, sizeof(s_slots));

    s_queue = xQueueCreate(HAL_ISR_QUEUE_DEPTH, sizeof(hal_isr_event_t));
    if (s_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = gpio_install_isr_service(0);
    if (err == ESP_ERR_INVALID_STATE) {
        err = ESP_OK;
    }
    if (err != ESP_OK) {
        vQueueDelete(s_queue);
        s_queue = NULL;
        return err;
    }
    s_service_installed = true;

    if (xTaskCreate(hal_isr_dispatch_task, "raf_isr", HAL_ISR_TASK_STACK, NULL,
                    4, NULL) != pdPASS) {
        vQueueDelete(s_queue);
        s_queue = NULL;
        return ESP_ERR_NO_MEM;
    }

    s_isr_initialized = true;
    ESP_LOGI(TAG, "ISR dispatcher ready (max=%d pins, queue=%d)",
             HAL_ISR_MAX_SLOTS, HAL_ISR_QUEUE_DEPTH);
    return ESP_OK;
}

esp_err_t raf_hal_gpio_isr_attach(int pin,
                                  raf_hal_gpio_edge_t edge,
                                  bool pullup,
                                  bool pulldown,
                                  raf_hal_gpio_isr_cb_t cb,
                                  void *ctx)
{
    if (!s_isr_initialized || !s_service_installed) {
        return ESP_ERR_INVALID_STATE;
    }
    if (cb == NULL || pin < 0) {
        return ESP_ERR_INVALID_ARG;
    }

    int free_idx = -1;
    for (int i = 0; i < HAL_ISR_MAX_SLOTS; i++) {
        if (s_slots[i].used && s_slots[i].pin == pin) {
            return ESP_ERR_INVALID_STATE;
        }
        if (!s_slots[i].used && free_idx < 0) {
            free_idx = i;
        }
    }
    if (free_idx < 0) {
        return ESP_ERR_NO_MEM;
    }

    gpio_int_type_t intr = GPIO_INTR_ANYEDGE;
    if (edge == RAF_HAL_GPIO_EDGE_NONE) intr = GPIO_INTR_DISABLE;
    else if (edge == RAF_HAL_GPIO_EDGE_POSEDGE) intr = GPIO_INTR_POSEDGE;
    else if (edge == RAF_HAL_GPIO_EDGE_NEGEDGE) intr = GPIO_INTR_NEGEDGE;

    const gpio_config_t io = {
        .pin_bit_mask = (1ULL << pin),
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = pullup ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        .pull_down_en = pulldown ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE,
        .intr_type    = intr,
    };

    esp_err_t err = gpio_config(&io);
    if (err != ESP_OK) {
        return err;
    }

    s_slots[free_idx].used = true;
    s_slots[free_idx].pin  = pin;
    s_slots[free_idx].cb   = cb;
    s_slots[free_idx].ctx  = ctx;

    err = gpio_isr_handler_add((gpio_num_t)pin, gpio_isr_trampoline,
                               (void *)(uintptr_t)free_idx);
    if (err != ESP_OK) {
        s_slots[free_idx].used = false;
        return err;
    }

    ESP_LOGI(TAG, "ISR attached GPIO %d (edge=%d)", pin, (int)edge);
    return ESP_OK;
}

esp_err_t raf_hal_gpio_isr_detach(int pin)
{
    for (int i = 0; i < HAL_ISR_MAX_SLOTS; i++) {
        if (s_slots[i].used && s_slots[i].pin == pin) {
            (void)gpio_isr_handler_remove((gpio_num_t)pin);
            s_slots[i].used = false;
            s_slots[i].cb   = NULL;
            s_slots[i].ctx  = NULL;
            return ESP_OK;
        }
    }
    return ESP_ERR_NOT_FOUND;
}
