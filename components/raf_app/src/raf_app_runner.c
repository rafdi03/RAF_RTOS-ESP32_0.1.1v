/*
 * raf_app_runner.c
 *
 *  RAF App - Application & Domain Logic Layer (Layer 4)
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 *
 *  Mengelola aturan bisnis utama (state machine aplikasi, alarm IMU,
 *  telemetri MQTT, tampilan UI LCD, serta command routing UART/CAN/MQTT)
 *  melalui Layer 2 (raf_modules) dan Layer 3 (raf_core, raf_com) tanpa
 *  menyentuh driver hardware secara langsung.
 */

#include "raf_app_runner.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "esp_log.h"

#include "raf_app.h"
#include "raf_app_isr.h"
#include "raf_core.h"
#include "raf_hal_sys.h"

static const char *TAG = "RAF_APP_RUN";

static raf_app_cfg_t           s_cfg;
static volatile raf_app_state_t s_app_state = RAF_APP_STATE_BOOT;

#if RAF_HAS_MOD_RELAY
static raf_relay_t s_relay;
static bool        s_relay_dirty = true;
static uint32_t    s_relay_tick_div = 0;
static uint32_t    s_relay_last_changes = 0;
#endif

#if RAF_HAS_MOD_IMU
static raf_imu_t s_imu;
static uint32_t  s_imu_pub_div = 0;
static bool      s_imu_alert = false;
static bool      s_imu_prev_alert = false;
#endif

#if RAF_HAS_MOD_LCD
static raf_lcd_t s_lcd;
static uint32_t  s_lcd_tick = 0;

#define LCD_ICON_WIFI_ON   0x01
#define LCD_ICON_WIFI_OFF  0x02
#define LCD_ICON_MQTT_ON   0x03
#define LCD_ICON_RELAY_ON  0x04
#define LCD_ICON_RELAY_OFF 0x05
#define LCD_ICON_ALERT     0x06

static const uint8_t s_lcd_icons[6][8] = {
    { 0x00, 0x0E, 0x11, 0x04, 0x0A, 0x00, 0x04, 0x00 }, /* WiFi ON */
    { 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x00, 0x00 }, /* WiFi OFF */
    { 0x04, 0x0E, 0x1F, 0x04, 0x1F, 0x0E, 0x04, 0x00 }, /* MQTT ON */
    { 0x0E, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x0E, 0x00 }, /* Relay ON */
    { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E, 0x00 }, /* Relay OFF */
    { 0x04, 0x0E, 0x0E, 0x0E, 0x04, 0x00, 0x04, 0x00 }, /* Alert */
};
#endif

/* ============================================================
 * Domain State Machine
 * ============================================================ */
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

static void update_domain_state(void)
{
#if RAF_HAS_MOD_IMU
    if (s_imu_alert) {
        s_app_state = RAF_APP_STATE_ALARM;
        return;
    }
#endif

    bool degraded = false;
#if RAF_HAS_MOD_RELAY
    if (!raf_relay_is_healthy(&s_relay)) {
        degraded = true;
    }
#endif
    if (s_cfg.com.enabled && s_cfg.com.wifi.enabled &&
        !raf_com_get_status().wifi_connected) {
        degraded = true;
    }

    s_app_state = degraded ? RAF_APP_STATE_DEGRADED : RAF_APP_STATE_NORMAL;
}

/* ============================================================
 * Domain Logic: Relay + MQTT Command Parsing
 * ============================================================ */
#if RAF_HAS_MOD_RELAY
static bool str_contains_ci(const char *haystack, const char *needle)
{
    if (haystack == NULL || needle == NULL) {
        return false;
    }
    const size_t nlen = strlen(needle);
    if (nlen == 0) {
        return false;
    }
    for (const char *p = haystack; *p != '\0'; p++) {
        if (strncasecmp(p, needle, nlen) == 0) {
            return true;
        }
    }
    return false;
}

static void on_mqtt_relay_cmd(const char *topic, const char *data,
                              size_t len, void *arg)
{
    (void)topic;
    (void)arg;

    if (data == NULL || len == 0) {
        return;
    }

    char buf[64];
    const size_t copy_len = (len < sizeof(buf) - 1) ? len : (sizeof(buf) - 1);
    memcpy(buf, data, copy_len);
    buf[copy_len] = '\0';

    ESP_LOGI(TAG, "MQTT relay cmd: %s", buf);

    if (str_contains_ci(buf, "toggle")) {
        (void)raf_relay_toggle(&s_relay, "mqtt");
    } else if (strcmp(buf, "1") == 0 || str_contains_ci(buf, "\"on\":true") ||
               str_contains_ci(buf, "\"state\":1") ||
               str_contains_ci(buf, "on")) {
        if (str_contains_ci(buf, "off")) {
            (void)raf_relay_set(&s_relay, false, "mqtt");
        } else {
            (void)raf_relay_set(&s_relay, true, "mqtt");
        }
    } else if (strcmp(buf, "0") == 0 || str_contains_ci(buf, "\"on\":false") ||
               str_contains_ci(buf, "\"state\":0") ||
               str_contains_ci(buf, "false") ||
               str_contains_ci(buf, "off")) {
        (void)raf_relay_set(&s_relay, false, "mqtt");
    } else {
        ESP_LOGW(TAG, "perintah relay tidak dikenal: %s", buf);
    }
}

static esp_err_t app_relay_init(void)
{
    esp_err_t err = raf_relay_init(&s_relay);
    if (err != ESP_OK) {
        return err;
    }

    if (s_cfg.com.enabled && s_cfg.topic_relay_cmd != NULL) {
        err = raf_com_cmd_register(s_cfg.topic_relay_cmd,
                                   on_mqtt_relay_cmd, NULL);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "daftar cmd relay MQTT dilewati: %s",
                     esp_err_to_name(err));
        }
    }
    return ESP_OK;
}

static void app_relay_task(void *arg)
{
    (void)arg;

    const raf_relay_status_t st = raf_relay_get_status(&s_relay);
    if (st.change_count != s_relay_last_changes) {
        s_relay_last_changes = st.change_count;
        s_relay_dirty = true;
    }

    s_relay_tick_div++;
    if ((s_relay_dirty || s_relay_tick_div >= 10U) &&
        s_cfg.topic_relay_state != NULL &&
        raf_com_get_state() == RAF_COM_STATE_RUNNING) {
        s_relay_dirty = false;
        s_relay_tick_div = 0;

        char payload[128];
        snprintf(payload, sizeof(payload),
                 "{\"state\":%d,\"on\":%s,\"src\":\"%s\",\"changes\":%lu}",
                 st.on ? 1 : 0, st.on ? "true" : "false",
                 st.last_source, (unsigned long)st.change_count);
        (void)raf_com_publish(s_cfg.topic_relay_state, payload, 0);
    }
}
#endif

/* ============================================================
 * Domain Logic: IMU Sampling, Shock Alarm & Telemetry
 * ============================================================ */
#if RAF_HAS_MOD_IMU
static esp_err_t app_imu_init(void)
{
    return raf_imu_init(&s_imu);
}

static void app_imu_task(void *arg)
{
    (void)arg;

    raf_imu_sample_t sample;
    if (raf_imu_read(&s_imu, &sample) != ESP_OK || !sample.valid) {
        return;
    }

    const bool alert = (sample.mag_g > s_cfg.imu_alert_g);
    s_imu_alert = alert;
    const bool trigger_alert = (alert && !s_imu_prev_alert);
    s_imu_prev_alert = alert;

    update_domain_state();

    s_imu_pub_div++;
    if ((s_imu_pub_div >= 10U || trigger_alert) &&
        s_cfg.topic_imu != NULL &&
        raf_com_get_state() == RAF_COM_STATE_RUNNING) {
        s_imu_pub_div = 0;

        char payload[160];
        snprintf(payload, sizeof(payload),
                 "{\"ax\":%.2f,\"ay\":%.2f,\"az\":%.2f,"
                 "\"mag\":%.2f,\"alert\":%s}",
                 sample.ax, sample.ay, sample.az,
                 sample.mag_g, alert ? "true" : "false");
        (void)raf_com_publish(s_cfg.topic_imu, payload, 0);
    }
}
#endif

/* ============================================================
 * Domain Logic: LCD 2x16 Presentation / UI View
 * ============================================================ */
#if RAF_HAS_MOD_LCD
static void fmt_signed_1d(char *out, float val)
{
    if (val > 9.9f) val = 9.9f;
    if (val < -9.9f) val = -9.9f;
    snprintf(out, 5, "%+4.1f", val);
}

static esp_err_t app_lcd_init(void)
{
    esp_err_t err = raf_lcd_init(&s_lcd);
    if (err != ESP_OK) {
        return err;
    }

    for (uint8_t i = 0; i < 6U; i++) {
        (void)raf_lcd_load_custom_char(&s_lcd, (uint8_t)(i + 1U),
                                       s_lcd_icons[i]);
    }
    (void)raf_lcd_write_line(&s_lcd, 0, " RAF FRAMEWORK  ");
    (void)raf_lcd_write_line(&s_lcd, 1, " Booting ESP32..");
    return ESP_OK;
}

static void app_lcd_task(void *arg)
{
    (void)arg;
    if (!raf_lcd_is_healthy(&s_lcd)) {
        return;
    }

    s_lcd_tick++;
    const raf_com_status_t com = raf_com_get_status();

#if RAF_HAS_MOD_RELAY
    const bool has_relay = raf_relay_is_healthy(&s_relay);
    const bool relay_on  = raf_relay_read(&s_relay);
#else
    const bool has_relay = false;
    const bool relay_on  = false;
#endif

#if RAF_HAS_MOD_IMU
    const raf_imu_sample_t imu = raf_imu_get_last(&s_imu);
    const bool  imu_valid = imu.valid;
    const bool  imu_alert = s_imu_alert;
    const float ax = imu.ax, ay = imu.ay, az = imu.az, mag_g = imu.mag_g;
#else
    const bool  imu_valid = false;
    const bool  imu_alert = false;
    const float ax = 0.0f, ay = 0.0f, az = 0.0f, mag_g = 0.0f;
#endif

    char line0[32];
    char line1[32];

    const char c_wifi = (char)(com.wifi_connected ? LCD_ICON_WIFI_ON
                                                  : LCD_ICON_WIFI_OFF);
    const char c_mqtt = (char)(com.mqtt_connected ? LCD_ICON_MQTT_ON : ' ');
    const unsigned long heap_kb =
        (unsigned long)((raf_hal_free_heap_bytes() / 1024U) % 1000U);

    if (imu_valid && imu_alert && ((s_lcd_tick & 1U) == 0)) {
        snprintf(line0, sizeof(line0), "%c%c%c!SHOCK! %4.1fg",
                 c_wifi, c_mqtt, (char)LCD_ICON_ALERT, mag_g);
    } else if (has_relay && imu_valid) {
        snprintf(line0, sizeof(line0), "%c%c RLY:%-3s %4.1fg",
                 c_wifi, c_mqtt, relay_on ? "ON" : "OFF", mag_g);
    } else if (has_relay) {
        snprintf(line0, sizeof(line0), "%c%c RLY:%-3s  B:%02lu",
                 c_wifi, c_mqtt, relay_on ? "ON" : "OFF",
                 (unsigned long)(com.buffer_count % 100U));
    } else if (imu_valid) {
        snprintf(line0, sizeof(line0), "%c%c IMU    %4.1fg",
                 c_wifi, c_mqtt, mag_g);
    } else {
        snprintf(line0, sizeof(line0), "%c%c RAF %-8s ",
                 c_wifi, c_mqtt, raf_app_state_name(s_app_state));
    }

    const uint32_t page = (s_lcd_tick / 6U) % 3U;

    if (!imu_valid) {
        if (page == 0 && has_relay) {
            snprintf(line1, sizeof(line1), "R:%-3s W:%s M:%s",
                     relay_on ? "ON" : "OFF",
                     com.wifi_connected ? "OK" : "--",
                     com.mqtt_connected ? "OK" : "--");
        } else if (page == 1) {
            snprintf(line1, sizeof(line1), "W:%s M:%s B:%02lu   ",
                     com.wifi_connected ? "OK" : "--",
                     com.mqtt_connected ? "OK" : "--",
                     (unsigned long)(com.buffer_count % 100U));
        } else {
            snprintf(line1, sizeof(line1), "UP:%02lu:%02lu H:%3luK",
                     (unsigned long)((com.uptime_s / 60U) % 100U),
                     (unsigned long)(com.uptime_s % 60U),
                     heap_kb);
        }
    } else if (page == 0) {
        char sx[5], sy[5], sz[5];
        fmt_signed_1d(sx, ax);
        fmt_signed_1d(sy, ay);
        fmt_signed_1d(sz, az);
        snprintf(line1, sizeof(line1), "X%sY%sZ%s ", sx, sy, sz);
    } else if (page == 1) {
        snprintf(line1, sizeof(line1), "X:%+5.2f Y:%+5.2f ", ax, ay);
    } else {
        snprintf(line1, sizeof(line1), "Z:%+5.2f H:%3luKB", az, heap_kb);
    }

    (void)raf_lcd_write_line(&s_lcd, 0, line0);
    (void)raf_lcd_write_line(&s_lcd, 1, line1);
}
#endif

/* ============================================================
 * Wired Link By-Request Command Handler & Telemetry
 * ============================================================ */
static void send_link_telemetry(void)
{
    const raf_com_status_t com = raf_com_get_status();

#if RAF_HAS_MOD_RELAY
    const int rly = raf_relay_read(&s_relay) ? 1 : 0;
#else
    const int rly = -1;
#endif

#if RAF_HAS_MOD_IMU
    const raf_imu_sample_t imu = raf_imu_get_last(&s_imu);
    const float ax  = imu.valid ? imu.ax : 0.0f;
    const float ay  = imu.valid ? imu.ay : 0.0f;
    const float az  = imu.valid ? imu.az : 0.0f;
    const float mag = imu.valid ? imu.mag_g : 0.0f;
#else
    const float ax = 0.0f, ay = 0.0f, az = 0.0f, mag = 0.0f;
#endif

    char out[256];
    snprintf(out, sizeof(out),
             "{\"dev\":\"%s\",\"state\":\"%s\",\"link\":\"%s\",\"relay\":%d,"
             "\"ax\":%.2f,\"ay\":%.2f,\"az\":%.2f,\"mag\":%.2f,"
             "\"wifi\":%d,\"mqtt\":%d,\"buf\":%lu,\"heap\":%lu}\r\n",
             (s_cfg.com.device_id != NULL) ? s_cfg.com.device_id : "-",
             raf_app_state_name(s_app_state),
             raf_com_link_name(raf_com_link_get_active()),
             rly, ax, ay, az, mag,
             com.wifi_connected ? 1 : 0,
             com.mqtt_connected ? 1 : 0,
             (unsigned long)com.buffer_count,
             (unsigned long)raf_hal_free_heap_bytes());
    (void)raf_com_link_send(out);
}

static void on_link_rx_line(const char *line, raf_com_link_type_t src, void *ctx)
{
    (void)ctx;
    const char *src_name = raf_com_link_name(src);

#if RAF_HAS_MOD_RELAY
    if (strcasecmp(line, "RELAY ON") == 0) {
        (void)raf_relay_set(&s_relay, true, src_name);
        (void)raf_com_link_send("{\"ack\":\"RELAY ON\"}\r\n");
        return;
    }
    if (strcasecmp(line, "RELAY OFF") == 0) {
        (void)raf_relay_set(&s_relay, false, src_name);
        (void)raf_com_link_send("{\"ack\":\"RELAY OFF\"}\r\n");
        return;
    }
    if (strcasecmp(line, "RELAY TOGGLE") == 0) {
        (void)raf_relay_toggle(&s_relay, src_name);
        (void)raf_com_link_send("{\"ack\":\"RELAY TOGGLE\"}\r\n");
        return;
    }
#else
    (void)src_name;
#endif

    if (strcasecmp(line, "STATUS") == 0 || strcasecmp(line, "DATA") == 0) {
        send_link_telemetry();
    } else if (strcasecmp(line, "CONFIG") == 0) {
        char cfg_out[192];
        snprintf(cfg_out, sizeof(cfg_out),
                 "{\"com\":%d,\"wifi\":%d,\"mqtt\":%d,\"health\":%d,"
                 "\"uart\":%d,\"can\":%d,\"link\":\"%s\"}\r\n",
                 s_cfg.com.enabled ? 1 : 0,
                 s_cfg.com.wifi.enabled ? 1 : 0,
                 s_cfg.com.mqtt.enabled ? 1 : 0,
                 s_cfg.com.health.enabled ? 1 : 0,
                 s_cfg.com.uart.enabled ? 1 : 0,
                 s_cfg.com.can.enabled ? 1 : 0,
                 raf_com_link_name(raf_com_link_get_active()));
        (void)raf_com_link_send(cfg_out);
    } else if (strcasecmp(line, "STATS") == 0) {
        raf_print_stats();
        (void)raf_com_link_send("{\"ack\":\"STATS_LOGGED\"}\r\n");
    } else if (strcasecmp(line, "REBOOT") == 0) {
        (void)raf_com_link_send("{\"ack\":\"REBOOTING\"}\r\n");
        raf_hal_reboot();
    } else {
        (void)raf_com_link_send("{\"err\":\"UNKNOWN_CMD\"}\r\n");
    }
}

/* ============================================================
 * System Monitor Task
 * ============================================================ */
static void monitor_task(void *arg)
{
    (void)arg;
    update_domain_state();

#if RAF_HAS_MOD_RELAY
    const int h_relay = raf_relay_is_healthy(&s_relay) ? 1 : 0;
#else
    const int h_relay = -1;
#endif
#if RAF_HAS_MOD_IMU
    const int h_imu = raf_imu_is_healthy(&s_imu) ? 1 : 0;
#else
    const int h_imu = -1;
#endif
#if RAF_HAS_MOD_LCD
    const int h_lcd = raf_lcd_is_healthy(&s_lcd) ? 1 : 0;
#else
    const int h_lcd = -1;
#endif

    ESP_LOGI(TAG, "state=%s | health: relay=%d imu=%d lcd=%d uart=%d can=%d link=%s",
             raf_app_state_name(s_app_state),
             h_relay, h_imu, h_lcd,
             raf_com_uart_is_healthy() ? 1 : 0,
             raf_com_can_is_healthy() ? 1 : 0,
             raf_com_link_name(raf_com_link_get_active()));

    const raf_com_status_t com = raf_com_get_status();
#if RAF_HAS_MOD_RELAY
    const char *rly_str = raf_relay_read(&s_relay) ? "ON" : "OFF";
#else
    const char *rly_str = "N/A";
#endif
#if RAF_HAS_MOD_IMU
    const raf_imu_sample_t imu = raf_imu_get_last(&s_imu);
    if (imu.valid) {
        ESP_LOGI(TAG, "LIVE: relay=%s | imu ax=%+.2f ay=%+.2f az=%+.2f mag=%.2fg%s | wifi=%d mqtt=%d",
                 rly_str, imu.ax, imu.ay, imu.az, imu.mag_g,
                 s_imu_alert ? " [SHOCK]" : "",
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
    esp_err_t err = ESP_OK;

    raf_app_print_config();

    /* 1. Komunikasi (WiFi, MQTT, Event Bus, Buffer, Cmd, Health, UART, CAN) */
    if (s_cfg.com.enabled) {
        err = raf_com_init(&s_cfg.com);
        if (err != ESP_OK) {
            return err;
        }
        (void)raf_com_link_set_rx_cb(on_link_rx_line, NULL);
    } else {
        ESP_LOGW(TAG, "raf_com dinonaktifkan dari app_config.h (APP_ENABLE_COM=0)");
    }

    /* 2. Interrupt GPIO dispatcher (lewat HAL) */
    err = raf_app_isr_init();
    if (err != ESP_OK) {
        return err;
    }

    /* 3. Konfigurasi handle driver Layer 2 (pin & alamat dari bsp_board.h) */
#if RAF_HAS_MOD_RELAY
    err = raf_relay_configure(&s_relay, &s_cfg.relay);
    if (err != ESP_OK) return err;
#endif
#if RAF_HAS_MOD_IMU
    err = raf_imu_configure(&s_imu, &s_cfg.imu);
    if (err != ESP_OK) return err;
#endif
#if RAF_HAS_MOD_LCD
    err = raf_lcd_configure(&s_lcd, &s_cfg.lcd);
    if (err != ESP_OK) return err;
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
            .init     = app_relay_init,
            .task = {
                .name            = "relay",
                .period_ms       = 1000,
                .phase_ms        = 50,
                .deadline_ms     = 200,
                .priority        = RAF_PRIO_HIGH,
                .core            = RAF_CORE_ANY,
                .stack_size      = 4096,
                .callback        = app_relay_task,
                .enabled_on_boot = true,
            },
        },
#endif
#if RAF_HAS_MOD_IMU
        {
            .name     = "imu",
            .required = false,
            .init     = app_imu_init,
            .task = {
                .name            = "imu",
                .period_ms       = 100,
                .phase_ms        = 100,
                .deadline_ms     = 50,
                .priority        = RAF_PRIO_MID,
                .core            = RAF_CORE_ANY,
                .stack_size      = 4096,
                .callback        = app_imu_task,
                .enabled_on_boot = true,
            },
        },
#endif
#if RAF_HAS_MOD_LCD
        {
            .name     = "lcd",
            .required = false,
            .init     = app_lcd_init,
            .task = {
                .name            = "lcd",
                .period_ms       = 500,
                .phase_ms        = 150,
                .deadline_ms     = 200,
                .priority        = RAF_PRIO_LOW,
                .core            = RAF_CORE_ANY,
                .stack_size      = 4096,
                .callback        = app_lcd_task,
                .enabled_on_boot = true,
            },
        },
#endif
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

    if (s_cfg.com.enabled) {
        err = raf_com_start();
        if (err != ESP_OK) return err;
    }

    update_domain_state();
    return ESP_OK;
}
