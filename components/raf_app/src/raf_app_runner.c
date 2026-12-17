/*
 * raf_app_runner.c
 *
 *  RAF App - Generic Framework Application Runner
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 *
 *  Mesin boot generik framework: menyalakan komunikasi (raf_com),
 *  dispatcher ISR (raf_app_isr), scheduler + TWDT (raf_core), serta
 *  mendaftarkan tabel modul yang diberikan aplikasi user (main/user_app.c).
 */

#include "raf_app_runner.h"

#include "esp_log.h"

#include "raf_app.h"
#include "raf_app_isr.h"
#include "raf_core.h"
#include "raf_hal_sys.h"

static const char *TAG = "RAF_APP_RUN";

static raf_app_cfg_t            s_cfg;
static volatile raf_app_state_t s_app_state = RAF_APP_STATE_BOOT;

void raf_app_set_state(raf_app_state_t st)
{
    s_app_state = st;
}

raf_app_state_t raf_app_get_state(void)
{
    return s_app_state;
}

const char *raf_app_state_name(raf_app_state_t st)
{
    switch (st) {
    case RAF_APP_STATE_BOOT:     return "BOOT";
    case RAF_APP_STATE_NORMAL:   return "NORMAL";
    case RAF_APP_STATE_ALARM:    return "ALARM";
    case RAF_APP_STATE_DEGRADED: return "DEGRADED";
    default:                     return "UNKNOWN";
    }
}

const raf_app_cfg_t *raf_app_get_config(void)
{
    return &s_cfg;
}

void raf_app_print_config(void)
{
    ESP_LOGI(TAG,
             "APP CFG: com=%d wifi=%d(ssid=%s) mqtt=%d(uri=%s) "
             "health=%d uart=%d(port=%d,baud=%d) can=%d(tx=%d,rx=%d,kbps=%lu)",
             s_cfg.com.enabled ? 1 : 0,
             s_cfg.com.wifi.enabled ? 1 : 0,
             (s_cfg.com.wifi.ssid != NULL) ? s_cfg.com.wifi.ssid : "-",
             s_cfg.com.mqtt.enabled ? 1 : 0,
             (s_cfg.com.mqtt.uri != NULL) ? s_cfg.com.mqtt.uri : "-",
             s_cfg.com.health.enabled ? 1 : 0,
             s_cfg.com.uart.enabled ? 1 : 0,
             s_cfg.com.uart.port_num,
             s_cfg.com.uart.baud,
             s_cfg.com.can.enabled ? 1 : 0,
             s_cfg.com.can.tx_pin,
             s_cfg.com.can.rx_pin,
             (unsigned long)s_cfg.com.can.bitrate_kbps);
}

const raf_app_cfg_t *raf_app_get_config(void)
{
    return &s_cfg;
}

void raf_app_print_config(void)
{
    ESP_LOGI(TAG,
             "APP CFG: com=%d wifi=%d(ssid=%s) mqtt=%d(uri=%s) "
             "health=%d uart=%d(port=%d,baud=%d) can=%d(tx=%d,rx=%d,kbps=%lu)",
             s_cfg.com.enabled ? 1 : 0,
             s_cfg.com.wifi.enabled ? 1 : 0,
             (s_cfg.com.wifi.ssid != NULL) ? s_cfg.com.wifi.ssid : "-",
             s_cfg.com.mqtt.enabled ? 1 : 0,
             (s_cfg.com.mqtt.uri != NULL) ? s_cfg.com.mqtt.uri : "-",
             s_cfg.com.health.enabled ? 1 : 0,
             s_cfg.com.uart.enabled ? 1 : 0,
             s_cfg.com.uart.port_num,
             s_cfg.com.uart.baud,
             s_cfg.com.can.enabled ? 1 : 0,
             s_cfg.com.can.tx_pin,
             s_cfg.com.can.rx_pin,
             (unsigned long)s_cfg.com.can.bitrate_kbps);
}

esp_err_t raf_app_boot(const raf_app_cfg_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    s_cfg = *cfg;
    s_app_state = RAF_APP_STATE_BOOT;

    raf_app_print_config();

    /* 1. Komunikasi (WiFi, MQTT, Event Bus, Buffer, Cmd, Health, UART, CAN) */
    if (s_cfg.com.enabled) {
        esp_err_t err = raf_com_init(&s_cfg.com);
        if (err != ESP_OK) {
            return err;
        }
        if (s_cfg.link_rx_cb != NULL) {
            (void)raf_com_link_set_rx_cb(s_cfg.link_rx_cb, s_cfg.link_rx_ctx);
        }
    } else {
        ESP_LOGW(TAG, "raf_com dinonaktifkan (APP_ENABLE_COM=0)");
    }

    /* 2. Interrupt GPIO dispatcher (lewat HAL) */
    esp_err_t err = raf_app_isr_init();
    if (err != ESP_OK) {
        return err;
    }

    /* 3. Scheduler & Task Watchdog (TWDT global diaktifkan di sini) */
    err = raf_init();
    if (err != ESP_OK) {
        return err;
    }

    /* 4. Daftarkan tabel modul user ke scheduler */
    if (s_cfg.modules != NULL && s_cfg.module_count > 0U) {
        err = raf_app_register_modules(s_cfg.modules, s_cfg.module_count);
        if (err != ESP_OK) {
            return err;
        }
    }

    /* 5. Jalankan seluruh task lalu nyalakan komunikasi */
    err = raf_start();
    if (err != ESP_OK) {
        return err;
    }

    if (s_cfg.com.enabled) {
        err = raf_com_start();
        if (err != ESP_OK) {
            return err;
        }
    }

    s_app_state = RAF_APP_STATE_NORMAL;
    return ESP_OK;
}
