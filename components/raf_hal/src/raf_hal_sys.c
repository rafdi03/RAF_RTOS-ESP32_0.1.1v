/*
 * raf_hal_sys.c
 *
 *  RAF HAL - ESP32 System Time, Delay, Heap, and Reset Implementation
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#include "raf_hal_sys.h"

#include "esp_rom_sys.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

uint64_t raf_hal_time_us(void)
{
    return (uint64_t)esp_timer_get_time();
}

void raf_hal_delay_us(uint32_t us)
{
    esp_rom_delay_us(us);
}

void raf_hal_delay_ms(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

uint32_t raf_hal_free_heap_bytes(void)
{
    return (uint32_t)esp_get_free_heap_size();
}

void raf_hal_reboot(void)
{
    esp_restart();
}
