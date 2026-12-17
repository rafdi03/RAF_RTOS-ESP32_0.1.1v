/*
 * raf_hal_i2c.c
 *
 *  RAF HAL - Shared ESP32 I2C Master Bus & Device Pool Implementation
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#include "raf_hal_i2c.h"

#include <stdbool.h>
#include <string.h>

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "RAF_HAL_I2C";

#define HAL_I2C_MAX_PORTS 2
#define HAL_I2C_MAX_DEVS  8

typedef struct {
    bool                    in_use;
    i2c_master_bus_handle_t bus;
    int                     sda_pin;
    int                     scl_pin;
    uint32_t                ref_count;
} hal_i2c_bus_slot_t;

struct raf_hal_i2c_dev {
    bool                    in_use;
    int                     port;
    i2c_master_dev_handle_t handle;
};

static hal_i2c_bus_slot_t    s_buses[HAL_I2C_MAX_PORTS];
static struct raf_hal_i2c_dev s_devs[HAL_I2C_MAX_DEVS];
static SemaphoreHandle_t     s_lock = NULL;

static void ensure_lock(void)
{
    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
    }
}

esp_err_t raf_hal_i2c_dev_init(const raf_hal_i2c_cfg_t *cfg,
                               raf_hal_i2c_dev_t *out_dev)
{
    if (cfg == NULL || out_dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *out_dev = NULL;

    if (cfg->port < 0 || cfg->port >= HAL_I2C_MAX_PORTS ||
        cfg->sda_pin < 0 || cfg->scl_pin < 0 ||
        cfg->sda_pin == cfg->scl_pin) {
        return ESP_ERR_INVALID_ARG;
    }

    ensure_lock();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);

    int dev_idx = -1;
    for (int i = 0; i < HAL_I2C_MAX_DEVS; i++) {
        if (!s_devs[i].in_use) {
            dev_idx = i;
            break;
        }
    }
    if (dev_idx < 0) {
        xSemaphoreGive(s_lock);
        return ESP_ERR_NO_MEM;
    }

    hal_i2c_bus_slot_t *bus = &s_buses[cfg->port];
    bool created_bus = false;

    if (!bus->in_use) {
        i2c_master_bus_config_t bus_cfg = {
            .i2c_port          = (i2c_port_num_t)cfg->port,
            .sda_io_num        = (gpio_num_t)cfg->sda_pin,
            .scl_io_num        = (gpio_num_t)cfg->scl_pin,
            .clk_source        = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .flags.enable_internal_pullup = true,
        };
        esp_err_t err = i2c_new_master_bus(&bus_cfg, &bus->bus);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "i2c_new_master_bus port=%d failed: %s",
                     cfg->port, esp_err_to_name(err));
            xSemaphoreGive(s_lock);
            return err;
        }
        bus->in_use    = true;
        bus->sda_pin   = cfg->sda_pin;
        bus->scl_pin   = cfg->scl_pin;
        bus->ref_count = 0;
        created_bus    = true;
    } else if (bus->sda_pin != cfg->sda_pin || bus->scl_pin != cfg->scl_pin) {
        ESP_LOGE(TAG, "I2C%d already active on SDA=%d SCL=%d (requested %d/%d)",
                 cfg->port, bus->sda_pin, bus->scl_pin,
                 cfg->sda_pin, cfg->scl_pin);
        xSemaphoreGive(s_lock);
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = i2c_master_probe(bus->bus, cfg->addr, 100);
    if (err != ESP_OK) {
        if (created_bus || bus->ref_count == 0) {
            (void)i2c_del_master_bus(bus->bus);
            memset(bus, 0, sizeof(*bus));
        }
        xSemaphoreGive(s_lock);
        return err;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = cfg->addr,
        .scl_speed_hz    = (cfg->clk_hz > 0) ? cfg->clk_hz : 100000U,
    };

    err = i2c_master_bus_add_device(bus->bus, &dev_cfg,
                                    &s_devs[dev_idx].handle);
    if (err != ESP_OK) {
        if (created_bus || bus->ref_count == 0) {
            (void)i2c_del_master_bus(bus->bus);
            memset(bus, 0, sizeof(*bus));
        }
        xSemaphoreGive(s_lock);
        return err;
    }

    s_devs[dev_idx].in_use = true;
    s_devs[dev_idx].port   = cfg->port;
    bus->ref_count++;
    *out_dev = &s_devs[dev_idx];

    xSemaphoreGive(s_lock);
    return ESP_OK;
}

esp_err_t raf_hal_i2c_dev_deinit(raf_hal_i2c_dev_t dev)
{
    if (dev == NULL || !dev->in_use) {
        return ESP_ERR_INVALID_ARG;
    }
    ensure_lock();
    if (s_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);

    const int port = dev->port;
    if (dev->handle != NULL) {
        (void)i2c_master_bus_rm_device(dev->handle);
    }
    memset(dev, 0, sizeof(*dev));

    if (port >= 0 && port < HAL_I2C_MAX_PORTS && s_buses[port].in_use) {
        if (s_buses[port].ref_count > 0) {
            s_buses[port].ref_count--;
        }
        if (s_buses[port].ref_count == 0 && s_buses[port].bus != NULL) {
            (void)i2c_del_master_bus(s_buses[port].bus);
            memset(&s_buses[port], 0, sizeof(s_buses[port]));
        }
    }

    xSemaphoreGive(s_lock);
    return ESP_OK;
}

esp_err_t raf_hal_i2c_write(raf_hal_i2c_dev_t dev, const uint8_t *data,
                            size_t len, uint32_t timeout_ms)
{
    if (dev == NULL || !dev->in_use || dev->handle == NULL ||
        data == NULL || len == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    return i2c_master_transmit(dev->handle, data, len, (int)timeout_ms);
}

esp_err_t raf_hal_i2c_write_read(raf_hal_i2c_dev_t dev,
                                 const uint8_t *tx, size_t tx_len,
                                 uint8_t *rx, size_t rx_len,
                                 uint32_t timeout_ms)
{
    if (dev == NULL || !dev->in_use || dev->handle == NULL ||
        tx == NULL || tx_len == 0 || rx == NULL || rx_len == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    return i2c_master_transmit_receive(dev->handle, tx, tx_len,
                                       rx, rx_len, (int)timeout_ms);
}
