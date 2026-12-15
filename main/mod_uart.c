/*
 * SPDX-FileCopyrightText: 2026 @rafdi
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file   mod_uart.c
 * @author @rafdi
 * @brief  Implementasi UART1 non-blocking untuk telemetri dan kontrol lokal.
 *
 * Struktur kode:
 *  - uart_send_telemetry() : kirim JSON gabungan (relay, IMU, WiFi, MQTT, heap).
 *  - handle_uart_line()    : eksekusi perintah RELAY ON/OFF/TOGGLE, STATUS,
 *                            STATS, dan REBOOT.
 *  - mod_uart_task()       : pantau RX buffer, parse baris, dan TX tiap 1 s.
 */

#include "mod_uart.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "driver/uart.h"
#include "esp_log.h"
#include "esp_system.h"

#include "app_config.h"
#include "mod_imu.h"
#include "mod_relay.h"
#include "raf_com.h"
#include "raf_core.h"

static const char *TAG = "MOD_UART";

#define UART_RX_BUF_SIZE 512
#define UART_LINE_MAX    96

static char     s_rx_line[UART_LINE_MAX];
static size_t   s_rx_len = 0;
static uint32_t s_tx_div = 0;
static bool     s_initialized = false;

static void uart_send_str(const char *s)
{
    if (s != NULL) {
        uart_write_bytes((uart_port_t)UART_PORT_NUM, s, strlen(s));
    }
}

static void uart_send_telemetry(void)
{
    const raf_com_status_t com = raf_com_get_status();
    const bool             rly = mod_relay_is_on();
    const mod_imu_data_t   imu = mod_imu_get_data();

    char out[224];
    snprintf(out, sizeof(out),
             "{\"dev\":\"%s\",\"relay\":%d,"
             "\"ax\":%.2f,\"ay\":%.2f,\"az\":%.2f,\"mag\":%.2f,"
             "\"wifi\":%d,\"mqtt\":%d,\"buf\":%lu,\"heap\":%lu}\r\n",
             APP_DEVICE_ID, rly ? 1 : 0,
             imu.valid ? imu.ax : 0.0f,
             imu.valid ? imu.ay : 0.0f,
             imu.valid ? imu.az : 0.0f,
             imu.valid ? imu.mag_g : 0.0f,
             com.wifi_connected ? 1 : 0,
             com.mqtt_connected ? 1 : 0,
             (unsigned long)com.buffer_count,
             (unsigned long)esp_get_free_heap_size());

    uart_send_str(out);
}

static void handle_uart_line(const char *line)
{
    if (line[0] == '\0') {
        return;
    }

    ESP_LOGI(TAG, "RX cmd: %s", line);

    if (strcasecmp(line, "RELAY ON") == 0) {
        mod_relay_set(true, "uart");
        uart_send_str("{\"ack\":\"RELAY ON\"}\r\n");
    } else if (strcasecmp(line, "RELAY OFF") == 0) {
        mod_relay_set(false, "uart");
        uart_send_str("{\"ack\":\"RELAY OFF\"}\r\n");
    } else if (strcasecmp(line, "RELAY TOGGLE") == 0) {
        mod_relay_toggle("uart");
        uart_send_str("{\"ack\":\"RELAY TOGGLE\"}\r\n");
    } else if (strcasecmp(line, "STATUS") == 0) {
        uart_send_telemetry();
    } else if (strcasecmp(line, "STATS") == 0) {
        raf_print_stats();
        uart_send_str("{\"ack\":\"STATS_LOGGED\"}\r\n");
    } else if (strcasecmp(line, "REBOOT") == 0) {
        uart_send_str("{\"ack\":\"REBOOTING\"}\r\n");
        esp_restart();
    } else {
        uart_send_str("{\"err\":\"UNKNOWN_CMD\"}\r\n");
    }
}

esp_err_t mod_uart_init(void)
{
    const uart_config_t cfg = {
        .baud_rate  = UART_BAUD,
        .data_bits  = UART_DATA_8_BITS,
        .parity     = UART_PARITY_DISABLE,
        .stop_bits  = UART_STOP_BITS_1,
        .flow_ctrl  = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    esp_err_t err = uart_driver_install((uart_port_t)UART_PORT_NUM,
                                        UART_RX_BUF_SIZE, 0, 0, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_driver_install gagal: %s", esp_err_to_name(err));
        return err;
    }

    err = uart_param_config((uart_port_t)UART_PORT_NUM, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_param_config gagal: %s", esp_err_to_name(err));
        return err;
    }

    err = uart_set_pin((uart_port_t)UART_PORT_NUM,
                       PIN_UART_TX, PIN_UART_RX,
                       UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_set_pin gagal: %s", esp_err_to_name(err));
        return err;
    }

    s_rx_len = 0;
    s_initialized = true;
    ESP_LOGI(TAG, "init OK (UART%d TX=%d RX=%d baud=%d)",
             UART_PORT_NUM, PIN_UART_TX, PIN_UART_RX, UART_BAUD);
    return ESP_OK;
}

bool mod_uart_is_healthy(void)
{
    return s_initialized;
}

void mod_uart_task(void *arg)
{
    (void)arg;

    size_t buffered = 0;
    if (uart_get_buffered_data_len((uart_port_t)UART_PORT_NUM, &buffered) == ESP_OK &&
        buffered > 400U) {
        ESP_LOGW(TAG, "RX buffer hampir penuh: %u byte", (unsigned)buffered);
    }

    uint8_t rx_buf[64];
    int n = uart_read_bytes((uart_port_t)UART_PORT_NUM,
                            rx_buf, sizeof(rx_buf), 0);
    for (int i = 0; i < n; i++) {
        const char ch = (char)rx_buf[i];
        if (ch == '\r' || ch == '\n') {
            if (s_rx_len > 0) {
                s_rx_line[s_rx_len] = '\0';
                handle_uart_line(s_rx_line);
                s_rx_len = 0;
            }
        } else if (s_rx_len < sizeof(s_rx_line) - 1) {
            s_rx_line[s_rx_len++] = ch;
        } else {
            ESP_LOGW(TAG, "baris RX melebihi %u byte, di-reset",
                     (unsigned)(sizeof(s_rx_line) - 1));
            s_rx_len = 0;
        }
    }

    s_tx_div++;
    if (s_tx_div >= (1000U / PERIOD_UART_MS)) {
        s_tx_div = 0;
        uart_send_telemetry();
    }
}
