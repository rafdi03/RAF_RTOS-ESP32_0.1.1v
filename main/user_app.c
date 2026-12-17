/*
 * user_app.c
 *
 *  RAF User Application (User Zone - Free to Edit / Replace)
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 *
 *  IMPORTANT FOR FRAMEWORK USERS:
 *    - The RELAY, IMU, and LCD modules below are ready-to-use [EXAMPLE] demos.
 *    - Feel free to remove or replace them with your own sensors/actuators.
 *    - Deleting driver files in components/raf_modules/ will NOT cause
 *      compilation errors because they are guarded by #if RAF_HAS_MOD_*.
 *    - You do NOT need to modify any files inside components/raf_app/.
 */

#include "user_app.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "esp_log.h"

#include "app_config.h"
#include "raf_app.h"
#include "raf_ble.h"
#include "raf_com.h"
#include "raf_core.h"
#include "raf_hal_sys.h"
#include "raf_logger.h"
#include "raf_modules.h"
#include "raf_ota.h"

static const char *TAG = "USER_APP";

/* ============================================================
 * [EXAMPLE 1] RELAY ACTUATOR
 * Remove this block if your project does not use a relay.
 * ============================================================ */
#if RAF_HAS_MOD_RELAY
static raf_relay_t s_relay;
static bool        s_relay_dirty = true;
static uint32_t    s_relay_tick_div = 0;
static uint32_t    s_relay_last_changes = 0;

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
        ESP_LOGW(TAG, "unknown relay command: %s", buf);
    }
}

static esp_err_t app_relay_init(void)
{
    esp_err_t err = raf_relay_init(&s_relay);
    if (err != ESP_OK) {
        return err;
    }

    const raf_app_cfg_t *cfg = raf_app_get_config();
    if (cfg != NULL && cfg->com.enabled) {
        err = raf_com_cmd_register(APP_TOPIC_CMD_RELAY,
                                   on_mqtt_relay_cmd, NULL);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "MQTT relay cmd registration skipped: %s",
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
    if (s_relay_dirty || s_relay_tick_div >= 10U) {
        s_relay_dirty = false;
        s_relay_tick_div = 0;

        char payload[128];
        snprintf(payload, sizeof(payload),
                 "{\"state\":%d,\"on\":%s,\"src\":\"%s\",\"changes\":%lu}",
                 st.on ? 1 : 0, st.on ? "true" : "false",
                 st.last_source, (unsigned long)st.change_count);
        if (raf_com_get_state() == RAF_COM_STATE_RUNNING) {
            (void)raf_com_publish(APP_TOPIC_RELAY, payload, 0);
        }
        (void)raf_logger_write("RELAY", payload);
        (void)raf_ble_send(payload);
    }
}
#endif

/* ============================================================
 * [EXAMPLE 2] IMU SENSOR (MPU6050) + SHOCK ALARM LOGIC
 * Remove this block if your project uses other sensors.
 * ============================================================ */
#if RAF_HAS_MOD_IMU
static raf_imu_t s_imu;
static uint32_t  s_imu_pub_div = 0;
static bool      s_imu_alert = false;
static bool      s_imu_prev_alert = false;
#endif

static void update_user_state(void)
{
#if RAF_HAS_MOD_IMU
    if (s_imu_alert) {
        raf_app_set_state(RAF_APP_STATE_ALARM);
        return;
    }
#endif

    bool degraded = false;
#if RAF_HAS_MOD_RELAY
    if (!raf_relay_is_healthy(&s_relay)) {
        degraded = true;
    }
#endif
    const raf_app_cfg_t *cfg = raf_app_get_config();
    if (cfg != NULL && cfg->com.enabled && cfg->com.wifi.enabled &&
        !raf_com_get_status().wifi_connected) {
        degraded = true;
    }

    raf_app_set_state(degraded ? RAF_APP_STATE_DEGRADED : RAF_APP_STATE_NORMAL);
}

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

    const bool alert = (sample.mag_g > IMU_ALERT_G);
    s_imu_alert = alert;
    const bool trigger_alert = (alert && !s_imu_prev_alert);
    s_imu_prev_alert = alert;

    update_user_state();

    s_imu_pub_div++;
    if (s_imu_pub_div >= 10U || trigger_alert) {
        s_imu_pub_div = 0;

        char payload[160];
        snprintf(payload, sizeof(payload),
                 "{\"ax\":%.2f,\"ay\":%.2f,\"az\":%.2f,"
                 "\"mag\":%.2f,\"alert\":%s}",
                 sample.ax, sample.ay, sample.az,
                 sample.mag_g, alert ? "true" : "false");
        if (raf_com_get_state() == RAF_COM_STATE_RUNNING) {
            (void)raf_com_publish(APP_TOPIC_IMU, payload, 0);
        }
        (void)raf_logger_write("IMU", payload);
        (void)raf_ble_send(payload);
    }
}
#endif

/* ============================================================
 * [EXAMPLE 3] 16x2 LCD DISPLAY
 * Remove this block if your project does not use an LCD.
 * ============================================================ */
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
                 c_wifi, c_mqtt, raf_app_state_name(raf_app_get_state()));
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
 * Unified Command Handler (UART / CAN / BLE / MQTT OTA)
 * ============================================================ */
typedef esp_err_t (*reply_fn_t)(const char *str);

static void send_status_telemetry(reply_fn_t reply)
{
    const raf_com_status_t com = raf_com_get_status();
    const raf_ota_status_t ota = raf_ota_get_status();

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
             "\"wifi\":%d,\"mqtt\":%d,\"ble\":%d,\"part\":\"%s\",\"heap\":%lu}\r\n",
             APP_DEVICE_ID,
             raf_app_state_name(raf_app_get_state()),
             raf_com_link_name(raf_com_link_get_active()),
             rly, ax, ay, az, mag,
             com.wifi_connected ? 1 : 0,
             com.mqtt_connected ? 1 : 0,
             raf_ble_is_connected() ? 1 : 0,
             (ota.running_partition[0] != '\0') ? ota.running_partition : "-",
             (unsigned long)raf_hal_free_heap_bytes());
    (void)reply(out);
}

static void on_log_read_line(const char *line, void *ctx)
{
    reply_fn_t reply = (reply_fn_t)ctx;
    if (reply == NULL) {
        return;
    }
    char out[252];
    snprintf(out, sizeof(out), "%s\r\n", line);
    (void)reply(out);
}

static void handle_text_cmd(const char *line, const char *src_name, reply_fn_t reply)
{
    if (line == NULL || reply == NULL) {
        return;
    }

#if RAF_HAS_MOD_RELAY
    if (strcasecmp(line, "RELAY ON") == 0) {
        (void)raf_relay_set(&s_relay, true, src_name);
        (void)reply("{\"ack\":\"RELAY ON\"}\r\n");
        return;
    }
    if (strcasecmp(line, "RELAY OFF") == 0) {
        (void)raf_relay_set(&s_relay, false, src_name);
        (void)reply("{\"ack\":\"RELAY OFF\"}\r\n");
        return;
    }
    if (strcasecmp(line, "RELAY TOGGLE") == 0) {
        (void)raf_relay_toggle(&s_relay, src_name);
        (void)reply("{\"ack\":\"RELAY TOGGLE\"}\r\n");
        return;
    }
#else
    (void)src_name;
#endif

    if (strcasecmp(line, "STATUS") == 0 || strcasecmp(line, "DATA") == 0) {
        send_status_telemetry(reply);
    } else if (strcasecmp(line, "CONFIG") == 0) {
        char cfg_out[192];
        snprintf(cfg_out, sizeof(cfg_out),
                 "{\"wired\":%d,\"wifi_mqtt\":%d,\"logger\":%d,"
                 "\"ble\":%d,\"ota\":%d,\"link\":\"%s\"}\r\n",
                 raf_service_is_wired_enabled() ? 1 : 0,
                 raf_service_is_wifi_mqtt_enabled() ? 1 : 0,
                 raf_service_is_logger_enabled() ? 1 : 0,
                 raf_service_is_ble_enabled() ? 1 : 0,
                 raf_service_is_ota_enabled() ? 1 : 0,
                 raf_com_link_name(raf_com_link_get_active()));
        (void)reply(cfg_out);
    } else if (strcasecmp(line, "LOG READ") == 0) {
        size_t sent = 0;
        esp_err_t lerr = raf_logger_read_lines(32U, on_log_read_line,
                                               (void *)reply, &sent);
        if (lerr == ESP_ERR_NOT_FOUND) {
            (void)reply("{\"log\":\"EMPTY\"}\r\n");
        } else if (lerr != ESP_OK) {
            (void)reply("{\"err\":\"LOG_NA\"}\r\n");
        } else {
            char done[64];
            snprintf(done, sizeof(done), "{\"ack\":\"LOG_READ\",\"lines\":%u}\r\n",
                     (unsigned)sent);
            (void)reply(done);
        }
    } else if (strcasecmp(line, "LOG STATS") == 0) {
        const raf_logger_stats_t lst = raf_logger_get_stats();
        char lout[192];
        snprintf(lout, sizeof(lout),
                 "{\"healthy\":%d,\"backend\":\"%s\",\"queued\":%lu,"
                 "\"written\":%lu,\"drop\":%lu,\"rot\":%lu,\"bytes\":%lu}\r\n",
                 lst.healthy ? 1 : 0,
                 raf_hal_storage_backend_name(lst.active_backend),
                 (unsigned long)lst.queued,
                 (unsigned long)lst.written,
                 (unsigned long)lst.dropped,
                 (unsigned long)lst.rotations,
                 (unsigned long)lst.file_bytes);
        (void)reply(lout);
    } else if (strcasecmp(line, "LOG CLEAR") == 0) {
        if (raf_logger_clear() == ESP_OK) {
            (void)reply("{\"ack\":\"LOG_CLEARED\"}\r\n");
        } else {
            (void)reply("{\"err\":\"LOG_NA\"}\r\n");
        }
    } else if (strcasecmp(line, "OTA STATUS") == 0) {
        const raf_ota_status_t ost = raf_ota_get_status();
        char oout[160];
        snprintf(oout, sizeof(oout),
                 "{\"init\":%d,\"state\":\"%s\",\"part\":\"%s\",\"err\":\"%s\"}\r\n",
                 ost.initialized ? 1 : 0,
                 raf_ota_state_name(ost.state),
                 (ost.running_partition[0] != '\0') ? ost.running_partition : "-",
                 esp_err_to_name(ost.last_err));
        (void)reply(oout);
    } else if (strcasecmp(line, "OTA") == 0) {
        esp_err_t oerr = raf_ota_start(NULL);
        if (oerr == ESP_OK) {
            (void)reply("{\"ack\":\"OTA_STARTED\"}\r\n");
        } else {
            char eout[96];
            snprintf(eout, sizeof(eout), "{\"err\":\"OTA_%s\"}\r\n",
                     esp_err_to_name(oerr));
            (void)reply(eout);
        }
    } else if (strncasecmp(line, "OTA ", 4) == 0) {
        esp_err_t oerr = raf_ota_start(line + 4);
        if (oerr == ESP_OK) {
            (void)reply("{\"ack\":\"OTA_STARTED\"}\r\n");
        } else {
            char eout[96];
            snprintf(eout, sizeof(eout), "{\"err\":\"OTA_%s\"}\r\n",
                     esp_err_to_name(oerr));
            (void)reply(eout);
        }
    } else if (strcasecmp(line, "STATS") == 0) {
        raf_print_stats();
        (void)reply("{\"ack\":\"STATS_LOGGED\"}\r\n");
    } else if (strcasecmp(line, "REBOOT") == 0) {
        (void)reply("{\"ack\":\"REBOOTING\"}\r\n");
        raf_hal_reboot();
    } else {
        (void)reply("{\"err\":\"UNKNOWN_CMD\"}\r\n");
    }
}

static void on_link_rx_line(const char *line, raf_com_link_type_t src, void *ctx)
{
    (void)ctx;
    handle_text_cmd(line, raf_com_link_name(src), raf_com_link_send);
}

static void on_ble_rx_line(const char *line, void *ctx)
{
    (void)ctx;
    handle_text_cmd(line, "BLE", raf_ble_send);
}

static void on_mqtt_ota_cmd(const char *topic, const char *data,
                            size_t len, void *arg)
{
    (void)topic;
    (void)arg;
    if (data == NULL || len == 0U) {
        (void)raf_ota_start(NULL);
        return;
    }

    char url[256];
    const size_t copy_len = (len < sizeof(url) - 1U) ? len : (sizeof(url) - 1U);
    memcpy(url, data, copy_len);
    url[copy_len] = '\0';

    if (strncasecmp(url, "http://", 7) == 0 ||
        strncasecmp(url, "https://", 8) == 0) {
        (void)raf_ota_start(url);
    } else {
        (void)raf_ota_start(NULL);
    }
}

static esp_err_t app_ota_cmd_init(void)
{
    if (raf_service_is_wifi_mqtt_enabled() && raf_service_is_ota_enabled()) {
        esp_err_t err = raf_com_cmd_register(APP_TOPIC_CMD_OTA,
                                             on_mqtt_ota_cmd, NULL);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "MQTT OTA cmd registration skipped: %s",
                     esp_err_to_name(err));
        }
    }
    return ESP_OK;
}

/* ============================================================
 * System Monitor Task (Logs Live Status Every 10 Seconds)
 * ============================================================ */
static void monitor_task(void *arg)
{
    (void)arg;
    update_user_state();

#if RAF_HAS_MOD_RELAY
    const int h_relay = raf_relay_is_healthy(&s_relay) ? 1 : 0;
    const char *rly_str = raf_relay_read(&s_relay) ? "ON" : "OFF";
#else
    const int h_relay = -1;
    const char *rly_str = "N/A";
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

    ESP_LOGI(TAG, "state=%s | health: relay=%d imu=%d lcd=%d uart=%d can=%d ble=%d log=%d link=%s",
             raf_app_state_name(raf_app_get_state()),
             h_relay, h_imu, h_lcd,
             raf_com_uart_is_healthy() ? 1 : 0,
             raf_com_can_is_healthy() ? 1 : 0,
             raf_ble_is_healthy() ? 1 : 0,
             raf_logger_is_healthy() ? 1 : 0,
             raf_com_link_name(raf_com_link_get_active()));

    const raf_com_status_t com = raf_com_get_status();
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

/* ============================================================
 * [USER TASK TABLE]
 * Add, remove, or adjust module periods & priorities here.
 * ============================================================ */
static const raf_module_t s_user_modules[] = {
#if RAF_HAS_MOD_RELAY
    {
        .name     = "relay",
        .required = true,
        .init     = app_relay_init,
        .task = {
            .name            = "relay",
            .period_ms       = PERIOD_RELAY_MS,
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
            .period_ms       = PERIOD_IMU_MS,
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
            .period_ms       = PERIOD_LCD_MS,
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
        .init     = app_ota_cmd_init,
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

esp_err_t user_app_start(const raf_com_cfg_t *com_cfg)
{
    if (com_cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /* Configure example drivers (pins from bsp_board.h) */
#if RAF_HAS_MOD_RELAY
    const raf_relay_cfg_t relay_cfg = {
        .pin          = PIN_RELAY,
        .active_level = RELAY_ACTIVE_LEVEL,
    };
    esp_err_t err = raf_relay_configure(&s_relay, &relay_cfg);
    if (err != ESP_OK) return err;
#endif

#if RAF_HAS_MOD_IMU
    const raf_imu_cfg_t imu_cfg = {
        .i2c_port = I2C_PORT_IMU,
        .sda_pin  = PIN_IMU_SDA,
        .scl_pin  = PIN_IMU_SCL,
        .i2c_addr = IMU_I2C_ADDR,
    };
    esp_err_t err_imu = raf_imu_configure(&s_imu, &imu_cfg);
    if (err_imu != ESP_OK) return err_imu;
#endif

#if RAF_HAS_MOD_LCD
    const raf_lcd_cfg_t lcd_cfg = {
        .i2c_port = I2C_PORT_LCD,
        .sda_pin  = PIN_LCD_SDA,
        .scl_pin  = PIN_LCD_SCL,
        .i2c_addr = LCD_I2C_ADDR,
    };
    esp_err_t err_lcd = raf_lcd_configure(&s_lcd, &lcd_cfg);
    if (err_lcd != ESP_OK) return err_lcd;
#endif

    const raf_logger_cfg_t logger_cfg = {
        .storage = {
            .backend         = APP_LOGGER_BACKEND,
            .partition_label = APP_LOGGER_PART_LABEL,
            .sd_mosi_pin     = PIN_SD_MOSI,
            .sd_miso_pin     = PIN_SD_MISO,
            .sd_sclk_pin     = PIN_SD_SCLK,
            .sd_cs_pin       = PIN_SD_CS,
            .sd_max_freq_khz = SD_MAX_FREQ_KHZ,
        },
        .filename       = APP_LOGGER_FILENAME,
        .ringbuf_bytes  = APP_LOGGER_RINGBUF_BYTES,
        .max_file_bytes = APP_LOGGER_MAX_FILE_BYTES,
    };

    const raf_ble_cfg_t ble_cfg = {
        .device_name      = APP_BLE_DEVICE_NAME,
        .tx_ringbuf_bytes = APP_BLE_TX_RINGBUF_BYTES,
    };

    const raf_ota_cfg_t ota_cfg = {
        .default_url          = APP_OTA_DEFAULT_URL,
        .cert_pem             = NULL,
        .timeout_ms           = APP_OTA_TIMEOUT_MS,
        .auto_reboot          = (APP_OTA_AUTO_REBOOT != 0),
        .auto_confirm_on_boot = true,
    };

    raf_services_reset();

    /* ============================================================
     * [SELECT FRAMEWORK SERVICES]
     * Simply comment out (//) or delete lines below if unused.
     * Will not cause compilation errors or boot failures.
     * ============================================================ */
    (void)raf_service_wired_enable(com_cfg, on_link_rx_line, NULL); /* UART / CAN (C01/C02) */
    (void)raf_service_wifi_mqtt_enable(com_cfg);                    /* WiFi + MQTT + Health */
    (void)raf_service_logger_enable(&logger_cfg);                   /* Flash/SD Data Logger */
    (void)raf_service_ble_enable(&ble_cfg, on_ble_rx_line, NULL);   /* Bluetooth BLE (NimBLE) */
    (void)raf_service_ota_enable(&ota_cfg);                         /* OTA + Rollback */

    return raf_services_boot(s_user_modules,
                             sizeof(s_user_modules) / sizeof(s_user_modules[0]));
}
