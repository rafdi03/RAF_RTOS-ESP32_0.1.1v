/*
 * raf_app_runner.c
 *
 *  RAF App - Pusat Kendali Aplikasi
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 *
 *  Cukup buka file ini untuk troubleshoot maupun pengembangan:
 *   1. Komunikasi (raf_com)  : raf_com_init() & raf_com_start() (WiFi, MQTT,
 *                              event bus, buffer, cmd, health, UART).
 *   2. Interrupt (GPIO ISR)  : raf_app_isr_init() + raf_app_isr_attach()
 *                              mendelegasikan ISR ke task aman-RTOS (R9).
 *   3. Watchdog (TWDT/IWDT)  : TWDT di-init & di-feed otomatis oleh raf_core
 *                              lewat raf_init() / raf_start(). IWDT dikelola
 *                              kernel ESP-IDF (sdkconfig) untuk menjaga ISR.
 *   4. Modul (raf_modules)   : tambah driver baru di components/raf_modules/,
 *                              lalu daftarkan perioda, prioritas, dan core
 *                              di array modules[] di bawah.
 */

#include "raf_app_runner.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "esp_log.h"
#include "esp_system.h"

#include "raf_app.h"
#include "raf_app_isr.h"
#include "raf_core.h"

static const char *TAG = "RAF_APP_RUN";

static raf_app_cfg_t s_cfg;

#if RAF_HAS_MOD_LCD
static void provide_lcd_view(raf_mod_lcd_view_t *out, void *ctx)
{
    (void)ctx;
    const raf_com_status_t com = raf_com_get_status();

    out->wifi_connected = com.wifi_connected;
    out->mqtt_connected = com.mqtt_connected;
    out->buffer_count   = com.buffer_count;
    out->uptime_s       = com.uptime_s;

#if RAF_HAS_MOD_RELAY
    out->has_relay = true;
    out->relay_on  = raf_mod_relay_is_on();
#endif

#if RAF_HAS_MOD_IMU
    const raf_mod_imu_data_t imu = raf_mod_imu_get_data();
    out->imu_valid = imu.valid;
    out->ax        = imu.ax;
    out->ay        = imu.ay;
    out->az        = imu.az;
    out->mag_g     = imu.mag_g;
    out->imu_alert = imu.alert;
#endif
}
#endif

static void send_uart_telemetry(void)
{
    const raf_com_status_t com = raf_com_get_status();

#if RAF_HAS_MOD_RELAY
    const int rly = raf_mod_relay_is_on() ? 1 : 0;
#else
    const int rly = -1;
#endif

#if RAF_HAS_MOD_IMU
    const raf_mod_imu_data_t imu = raf_mod_imu_get_data();
    const float ax  = imu.valid ? imu.ax : 0.0f;
    const float ay  = imu.valid ? imu.ay : 0.0f;
    const float az  = imu.valid ? imu.az : 0.0f;
    const float mag = imu.valid ? imu.mag_g : 0.0f;
#else
    const float ax = 0.0f, ay = 0.0f, az = 0.0f, mag = 0.0f;
#endif

    char out[224];
    snprintf(out, sizeof(out),
             "{\"dev\":\"%s\",\"relay\":%d,"
             "\"ax\":%.2f,\"ay\":%.2f,\"az\":%.2f,\"mag\":%.2f,"
             "\"wifi\":%d,\"mqtt\":%d,\"buf\":%lu,\"heap\":%lu}\r\n",
             (s_cfg.com.device_id != NULL) ? s_cfg.com.device_id : "-",
             rly, ax, ay, az, mag,
             com.wifi_connected ? 1 : 0,
             com.mqtt_connected ? 1 : 0,
             (unsigned long)com.buffer_count,
             (unsigned long)esp_get_free_heap_size());
    (void)raf_com_uart_write_str(out);
}

static void on_uart_rx_line(const char *line, void *ctx)
{
    (void)ctx;

#if RAF_HAS_MOD_RELAY
    if (strcasecmp(line, "RELAY ON") == 0) {
        raf_mod_relay_set(true, "uart");
        (void)raf_com_uart_write_str("{\"ack\":\"RELAY ON\"}\r\n");
        return;
    }
    if (strcasecmp(line, "RELAY OFF") == 0) {
        raf_mod_relay_set(false, "uart");
        (void)raf_com_uart_write_str("{\"ack\":\"RELAY OFF\"}\r\n");
        return;
    }
    if (strcasecmp(line, "RELAY TOGGLE") == 0) {
        raf_mod_relay_toggle("uart");
        (void)raf_com_uart_write_str("{\"ack\":\"RELAY TOGGLE\"}\r\n");
        return;
    }
#endif

    if (strcasecmp(line, "STATUS") == 0) {
        send_uart_telemetry();
    } else if (strcasecmp(line, "STATS") == 0) {
        raf_print_stats();
        (void)raf_com_uart_write_str("{\"ack\":\"STATS_LOGGED\"}\r\n");
    } else if (strcasecmp(line, "REBOOT") == 0) {
        (void)raf_com_uart_write_str("{\"ack\":\"REBOOTING\"}\r\n");
        esp_restart();
    } else {
        (void)raf_com_uart_write_str("{\"err\":\"UNKNOWN_CMD\"}\r\n");
    }
}

static void uart_telemetry_task(void *arg)
{
    (void)arg;
    send_uart_telemetry();
}

static void monitor_task(void *arg)
{
    (void)arg;

#if RAF_HAS_MOD_RELAY
    const int h_relay = raf_mod_relay_is_healthy() ? 1 : 0;
#else
    const int h_relay = -1;
#endif
#if RAF_HAS_MOD_IMU
    const int h_imu = raf_mod_imu_is_healthy() ? 1 : 0;
#else
    const int h_imu = -1;
#endif
#if RAF_HAS_MOD_LCD
    const int h_lcd = raf_mod_lcd_is_healthy() ? 1 : 0;
#else
    const int h_lcd = -1;
#endif

    ESP_LOGI(TAG, "module health: relay=%d imu=%d lcd=%d uart=%d",
             h_relay, h_imu, h_lcd, raf_com_uart_is_healthy() ? 1 : 0);

    const raf_com_status_t com = raf_com_get_status();
#if RAF_HAS_MOD_RELAY
    const char *rly_str = raf_mod_relay_is_on() ? "ON" : "OFF";
#else
    const char *rly_str = "N/A";
#endif
#if RAF_HAS_MOD_IMU
    const raf_mod_imu_data_t imu = raf_mod_imu_get_data();
    if (imu.valid) {
        ESP_LOGI(TAG, "LIVE: relay=%s | imu ax=%+.2f ay=%+.2f az=%+.2f mag=%.2fg%s | wifi=%d mqtt=%d",
                 rly_str, imu.ax, imu.ay, imu.az, imu.mag_g,
                 imu.alert ? " [SHOCK]" : "",
                 com.wifi_connected ? 1 : 0, com.mqtt_connected ? 1 : 0);
    } else {
        ESP_LOGI(TAG, "LIVE: relay=%s | imu=N/A | wifi=%d mqtt=%d",
                 rly_str, com.wifi_connected ? 1 : 0, com.mqtt_connected ? 1 : 0);
    }
#else
    ESP_LOGI(TAG, "LIVE: relay=%s | wifi=%d mqtt=%d",
             rly_str, com.wifi_connected ? 1 : 0, com.mqtt_connected ? 1 : 0);
#endif
    raf_print_stats();
}

esp_err_t raf_app_boot(const raf_app_cfg_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    s_cfg = *cfg;

    /* 1. Komunikasi (WiFi, MQTT, Event Bus, Buffer, Cmd, Health, UART) */
    esp_err_t err = raf_com_init(&s_cfg.com);
    if (err != ESP_OK) {
        return err;
    }
    (void)raf_com_uart_set_rx_cb(on_uart_rx_line, NULL);

    /* 2. Interrupt GPIO dispatcher (aman RTOS; panggil raf_app_isr_attach di bawah) */
    err = raf_app_isr_init();
    if (err != ESP_OK) {
        return err;
    }

    /* 3. Konfigurasi modul hardware (pin & topik dari app_config.h) */
#if RAF_HAS_MOD_RELAY
    err = raf_mod_relay_configure(&s_cfg.relay);
    if (err != ESP_OK) return err;
#endif
#if RAF_HAS_MOD_IMU
    err = raf_mod_imu_configure(&s_cfg.imu);
    if (err != ESP_OK) return err;
#endif
#if RAF_HAS_MOD_LCD
    err = raf_mod_lcd_configure(&s_cfg.lcd);
    if (err != ESP_OK) return err;
    (void)raf_mod_lcd_set_view_fn(provide_lcd_view, NULL);
#endif

    /* 4. Scheduler & Task Watchdog (TWDT global diaktifkan di sini) */
    err = raf_init();
    if (err != ESP_OK) return err;

    /* 5. Tabel task aplikasi: urutan elemen = urutan init = Task ID (#1, #2, ...) */
    const raf_module_t modules[] = {
#if RAF_HAS_MOD_RELAY
        {
            .name     = "relay",
            .required = true,
            .init     = raf_mod_relay_init,
            .task = {
                .name            = "relay",
                .period_ms       = 1000,
                .phase_ms        = 50,
                .deadline_ms     = 200,
                .priority        = RAF_PRIO_HIGH,
                .core            = RAF_CORE_ANY,
                .stack_size      = 4096,
                .callback        = raf_mod_relay_task,
                .enabled_on_boot = true,
            },
        },
#endif
#if RAF_HAS_MOD_IMU
        {
            .name     = "imu",
            .required = false,
            .init     = raf_mod_imu_init,
            .task = {
                .name            = "imu",
                .period_ms       = 100,
                .phase_ms        = 100,
                .deadline_ms     = 50,
                .priority        = RAF_PRIO_MID,
                .core            = RAF_CORE_ANY,
                .stack_size      = 4096,
                .callback        = raf_mod_imu_task,
                .enabled_on_boot = true,
            },
        },
#endif
#if RAF_HAS_MOD_LCD
        {
            .name     = "lcd",
            .required = false,
            .init     = raf_mod_lcd_init,
            .task = {
                .name            = "lcd",
                .period_ms       = 500,
                .phase_ms        = 150,
                .deadline_ms     = 200,
                .priority        = RAF_PRIO_LOW,
                .core            = RAF_CORE_ANY,
                .stack_size      = 4096,
                .callback        = raf_mod_lcd_task,
                .enabled_on_boot = true,
            },
        },
#endif
        {
            .name     = "uart_tx",
            .required = false,
            .task = {
                .name            = "uart_tx",
                .period_ms       = 1000,
                .phase_ms        = 200,
                .deadline_ms     = 100,
                .priority        = RAF_PRIO_LOW,
                .core            = RAF_CORE_ANY,
                .stack_size      = 3072,
                .callback        = uart_telemetry_task,
                .enabled_on_boot = true,
            },
        },
        {
            .name     = "monitor",
            .required = false,
            .task = {
                .name            = "monitor",
                .period_ms       = 10000,
                .phase_ms        = 5000,
                .priority        = RAF_PRIO_LOW,
                .core            = RAF_CORE_ANY,
                .stack_size      = 3072,
                .callback        = monitor_task,
                .enabled_on_boot = true,
            },
        },
    };

    err = raf_app_register_modules(modules,
                                   sizeof(modules) / sizeof(modules[0]));
    if (err != ESP_OK) return err;

    /* 6. Jalankan seluruh task (auto-expand & feed TWDT) lalu nyalakan komunikasi */
    err = raf_start();
    if (err != ESP_OK) return err;

    return raf_com_start();
}
