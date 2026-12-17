/*
 * raf_mod_relay.c
 *
 *  RAF Modules - Generic Relay Device Driver Implementation (Layer 2)
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 */

#include "raf_mod_relay.h"

#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "raf_hal_gpio.h"

static const char *TAG = "RAF_MOD_RELAY";

static void apply_gpio(const raf_relay_t *dev, bool on)
{
    const int level = on ? (dev->cfg.active_level ? 1 : 0)
                         : (dev->cfg.active_level ? 0 : 1);
    (void)raf_hal_gpio_write(dev->cfg.pin, level);
}

esp_err_t raf_relay_configure(raf_relay_t *dev, const raf_relay_cfg_t *cfg)
{
    if (dev == NULL || cfg == NULL || cfg->pin < 0) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(dev, 0, sizeof(*dev));
    dev->cfg = *cfg;
    strncpy(dev->last_source, "boot", sizeof(dev->last_source) - 1);
    dev->configured = true;
    return ESP_OK;
}

esp_err_t raf_relay_init(raf_relay_t *dev)
{
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!dev->configured) {
        return ESP_ERR_INVALID_STATE;
    }
    if (dev->initialized) {
        return ESP_OK;
    }

    SemaphoreHandle_t mtx = xSemaphoreCreateMutex();
    if (mtx == NULL) {
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = raf_hal_gpio_config(dev->cfg.pin, RAF_HAL_GPIO_OUTPUT,
                                        false, true);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "gpio_config failed: %s", esp_err_to_name(err));
        vSemaphoreDelete(mtx);
        return err;
    }

    dev->lock = (void *)mtx;
    dev->on = false;
    apply_gpio(dev, false);
    dev->initialized = true;

    ESP_LOGI(TAG, "init OK (GPIO %d, active=%d, state=OFF)",
             dev->cfg.pin, dev->cfg.active_level);
    return ESP_OK;
}

esp_err_t raf_relay_deinit(raf_relay_t *dev)
{
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (dev->initialized) {
        apply_gpio(dev, false);
        dev->initialized = false;
    }
    if (dev->lock != NULL) {
        vSemaphoreDelete((SemaphoreHandle_t)dev->lock);
        dev->lock = NULL;
    }
    return ESP_OK;
}

esp_err_t raf_relay_set(raf_relay_t *dev, bool on, const char *source)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    SemaphoreHandle_t mtx = (SemaphoreHandle_t)dev->lock;
    if (mtx != NULL) {
        xSemaphoreTake(mtx, portMAX_DELAY);
    }

    const bool changed = (dev->on != on);
    dev->on = on;
    apply_gpio(dev, on);
    if (changed) {
        dev->change_count++;
    }
    if (source != NULL) {
        strncpy(dev->last_source, source, sizeof(dev->last_source) - 1);
        dev->last_source[sizeof(dev->last_source) - 1] = '\0';
    }

    if (mtx != NULL) {
        xSemaphoreGive(mtx);
    }

    ESP_LOGI(TAG, "relay -> %s (src=%s)", on ? "ON" : "OFF",
             (source != NULL) ? source : "-");
    return ESP_OK;
}

esp_err_t raf_relay_toggle(raf_relay_t *dev, const char *source)
{
    if (dev == NULL || !dev->initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    SemaphoreHandle_t mtx = (SemaphoreHandle_t)dev->lock;
    if (mtx != NULL) {
        xSemaphoreTake(mtx, portMAX_DELAY);
    }

    dev->on = !dev->on;
    const bool on = dev->on;
    apply_gpio(dev, on);
    dev->change_count++;
    if (source != NULL) {
        strncpy(dev->last_source, source, sizeof(dev->last_source) - 1);
        dev->last_source[sizeof(dev->last_source) - 1] = '\0';
    }

    if (mtx != NULL) {
        xSemaphoreGive(mtx);
    }

    ESP_LOGI(TAG, "relay -> %s (src=%s, toggle)", on ? "ON" : "OFF",
             (source != NULL) ? source : "-");
    return ESP_OK;
}

bool raf_relay_read(const raf_relay_t *dev)
{
    if (dev == NULL || !dev->initialized) {
        return false;
    }
    bool v = false;
    SemaphoreHandle_t mtx = (SemaphoreHandle_t)dev->lock;
    if (mtx != NULL) {
        xSemaphoreTake(mtx, portMAX_DELAY);
    }
    v = dev->on;
    if (mtx != NULL) {
        xSemaphoreGive(mtx);
    }
    return v;
}

bool raf_relay_is_healthy(const raf_relay_t *dev)
{
    return (dev != NULL) && dev->initialized;
}

raf_relay_status_t raf_relay_get_status(const raf_relay_t *dev)
{
    raf_relay_status_t st;
    memset(&st, 0, sizeof(st));
    if (dev == NULL || !dev->initialized) {
        return st;
    }

    SemaphoreHandle_t mtx = (SemaphoreHandle_t)dev->lock;
    if (mtx != NULL) {
        xSemaphoreTake(mtx, portMAX_DELAY);
    }
    st.on = dev->on;
    st.change_count = dev->change_count;
    strncpy(st.last_source, dev->last_source, sizeof(st.last_source) - 1);
    if (mtx != NULL) {
        xSemaphoreGive(mtx);
    }
    return st;
}
