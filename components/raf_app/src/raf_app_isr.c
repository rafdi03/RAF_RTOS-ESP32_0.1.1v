/*
 * raf_app_isr.c
 *
 *  RAF App - GPIO Interrupt Dispatcher Implementation
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#include "raf_app_isr.h"

#include <string.h>

#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "RAF_APP_ISR";

#define ISR_MAX_SLOTS   8
#define ISR_QUEUE_DEPTH 32
#define ISR_TASK_STACK  3072

typedef struct {
    bool             used;
    int              gpio_num;
    raf_app_isr_cb_t cb;
    void            *ctx;
} isr_slot_t;

typedef struct {
    uint8_t  slot_idx;
    int      gpio_num;
    int      level;
    uint64_t ts_us;
} isr_event_t;

static isr_slot_t    s_slots[ISR_MAX_SLOTS];
static QueueHandle_t s_queue = NULL;
static bool          s_service_installed = false;
static bool          s_initialized = false;

static void IRAM_ATTR gpio_isr_trampoline(void *arg)
{
    const uint8_t idx = (uint8_t)(uintptr_t)arg;
    if (idx >= ISR_MAX_SLOTS || s_queue == NULL) {
        return;
    }

    const isr_event_t ev = {
        .slot_idx = idx,
        .gpio_num = s_slots[idx].gpio_num,
        .level    = gpio_get_level((gpio_num_t)s_slots[idx].gpio_num),
        .ts_us    = (uint64_t)esp_timer_get_time(),
    };

    BaseType_t woken = pdFALSE;
    (void)xQueueSendFromISR(s_queue, &ev, &woken);
    if (woken == pdTRUE) {
        portYIELD_FROM_ISR();
    }
}

static void isr_dispatch_task(void *arg)
{
    (void)arg;
    isr_event_t ev;

    while (1) {
        if (xQueueReceive(s_queue, &ev, portMAX_DELAY) == pdTRUE) {
            if (ev.slot_idx < ISR_MAX_SLOTS && s_slots[ev.slot_idx].used &&
                s_slots[ev.slot_idx].cb != NULL) {
                s_slots[ev.slot_idx].cb(ev.gpio_num, ev.level, ev.ts_us,
                                        s_slots[ev.slot_idx].ctx);
            }
        }
    }
}

esp_err_t raf_app_isr_init(void)
{
    if (s_initialized) {
        return ESP_OK;
    }

    memset(s_slots, 0, sizeof(s_slots));

    s_queue = xQueueCreate(ISR_QUEUE_DEPTH, sizeof(isr_event_t));
    if (s_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = gpio_install_isr_service(0);
    if (err == ESP_ERR_INVALID_STATE) {
        err = ESP_OK; /* Sudah terpasang oleh modul lain */
    }
    if (err != ESP_OK) {
        vQueueDelete(s_queue);
        s_queue = NULL;
        return err;
    }
    s_service_installed = true;

    if (xTaskCreate(isr_dispatch_task, "raf_isr", ISR_TASK_STACK, NULL,
                    4, NULL) != pdPASS) {
        vQueueDelete(s_queue);
        s_queue = NULL;
        return ESP_ERR_NO_MEM;
    }

    s_initialized = true;
    ESP_LOGI(TAG, "ISR dispatcher siap (max=%d pin, queue=%d)",
             ISR_MAX_SLOTS, ISR_QUEUE_DEPTH);
    return ESP_OK;
}

esp_err_t raf_app_isr_attach(int gpio_num,
                             raf_app_isr_edge_t edge,
                             bool pullup,
                             bool pulldown,
                             raf_app_isr_cb_t cb,
                             void *ctx)
{
    if (!s_initialized || !s_service_installed) {
        return ESP_ERR_INVALID_STATE;
    }
    if (cb == NULL || gpio_num < 0) {
        return ESP_ERR_INVALID_ARG;
    }

    int free_idx = -1;
    for (int i = 0; i < ISR_MAX_SLOTS; i++) {
        if (s_slots[i].used && s_slots[i].gpio_num == gpio_num) {
            return ESP_ERR_INVALID_STATE; /* Sudah terdaftar */
        }
        if (!s_slots[i].used && free_idx < 0) {
            free_idx = i;
        }
    }
    if (free_idx < 0) {
        return ESP_ERR_NO_MEM;
    }

    gpio_int_type_t intr = GPIO_INTR_ANYEDGE;
    if (edge == RAF_ISR_POSEDGE) intr = GPIO_INTR_POSEDGE;
    else if (edge == RAF_ISR_NEGEDGE) intr = GPIO_INTR_NEGEDGE;

    const gpio_config_t io = {
        .pin_bit_mask = (1ULL << gpio_num),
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
    s_slots[free_idx].gpio_num = gpio_num;
    s_slots[free_idx].cb = cb;
    s_slots[free_idx].ctx = ctx;

    err = gpio_isr_handler_add((gpio_num_t)gpio_num, gpio_isr_trampoline,
                               (void *)(uintptr_t)free_idx);
    if (err != ESP_OK) {
        s_slots[free_idx].used = false;
        return err;
    }

    ESP_LOGI(TAG, "ISR attached GPIO %d (edge=%d)", gpio_num, (int)edge);
    return ESP_OK;
}

esp_err_t raf_app_isr_detach(int gpio_num)
{
    for (int i = 0; i < ISR_MAX_SLOTS; i++) {
        if (s_slots[i].used && s_slots[i].gpio_num == gpio_num) {
            (void)gpio_isr_handler_remove((gpio_num_t)gpio_num);
            s_slots[i].used = false;
            s_slots[i].cb = NULL;
            s_slots[i].ctx = NULL;
            return ESP_OK;
        }
    }
    return ESP_ERR_NOT_FOUND;
}
