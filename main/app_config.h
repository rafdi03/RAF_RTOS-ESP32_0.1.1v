/*
 * app_config.h
 *
 *  RAF Framework - Konfigurasi Aplikasi Tunggal
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 *
 *  Berisi identitas device, switch fitur, kredensial WiFi/MQTT, topik,
 *  perioda task, dan threshold aplikasi. Pemetaan pin board ada di bsp_board.h.
 *  Wajib ASCII murni agar idf.py tidak error pada console Windows cp1252.
 */

#pragma once

#include "bsp_board.h"

// ============ IDENTITAS DEVICE ============
#define APP_DEVICE_ID "esp32-dev-01-a1b2"
#define APP_DEVICE_MODEL "raf-generic-v1"
#define APP_FW_VERSION "1.0.0"

// ============ MASTER SWITCH KOMUNIKASI (RAF_COM) ============
// Cukup ubah di sini (app_config.h) untuk mengaktifkan/mematikan fitur:
#define APP_ENABLE_COM      1   // 1 = raf_com aktif, 0 = seluruh raf_com mati
#define APP_ENABLE_MQTT     1   // 1 = MQTT client aktif
#define APP_ENABLE_HEALTH   1   // 1 = Health beacon JSON aktif
#define APP_ENABLE_UART     1   // 1 = UART link aktif
#define APP_ENABLE_CAN      1   // 1 = CAN Bus (TWAI) link aktif

// ============ WIFI (STA) ============
// 1 = WiFi aktif. Set 0 untuk uji QEMU / board tanpa RF: driver WiFi
// tidak di-init sama sekali, sehingga tidak ada error PHY di emulator.
// Ganti placeholder ini secara lokal; jangan commit kredensial WiFi asli.
#define APP_ENABLE_WIFI 1
#define APP_WIFI_SSID "YOUR_WIFI_SSID"
#define APP_WIFI_PASSWORD "YOUR_WIFI_PASSWORD"
#define APP_WIFI_RETRY_MAX 20
#define APP_WIFI_RETRY_DELAY_MS 2000

// ============ MQTT ============
#define APP_MQTT_URI "mqtt://broker.emqx.io:1883"
#define APP_MQTT_USER "emqx"
#define APP_MQTT_PASS "public"
#define APP_MQTT_KEEPALIVE_S 60
#define APP_MQTT_LWT_TOPIC "device/" APP_DEVICE_ID "/online"
#define APP_MQTT_LWT_OFFLINE "0"
#define APP_MQTT_LWT_ONLINE "1"

// Topik - skema tetap supaya dashboard tinggal subscribe
// Catatan: topik IMU dan RELAY di bawah adalah [CONTOH] untuk demo.
#define APP_TOPIC_PREFIX "device/" APP_DEVICE_ID
#define APP_TOPIC_IMU APP_TOPIC_PREFIX "/imu"             // [CONTOH]
#define APP_TOPIC_RELAY APP_TOPIC_PREFIX "/relay/state"   // [CONTOH]
#define APP_TOPIC_HEALTH APP_TOPIC_PREFIX "/health"
#define APP_TOPIC_CMD_RELAY APP_TOPIC_PREFIX "/relay/cmd" // [CONTOH]
#define APP_TOPIC_CMD_OTA APP_TOPIC_PREFIX "/cmd/ota"
#define APP_TOPIC_CMD_REBOOT APP_TOPIC_PREFIX "/cmd/reboot"

// ============ PERIODA TASK (ms) ============
#define PERIOD_IMU_MS       100   // [CONTOH] sensor IMU
#define PERIOD_LCD_MS       500   // [CONTOH] display LCD
#define PERIOD_UART_MS      50
#define PERIOD_RELAY_MS     1000  // [CONTOH] aktuator relay
#define PERIOD_HEALTH_MS    30000

// ============ THRESHOLD & BUFFER ============
#define IMU_ALERT_G         2.5f  // [CONTOH] threshold shock IMU
#define BUFFER_SIZE_BYTES   4096
#define BUFFER_TTL_MS       600000
#define CMD_QUEUE_DEPTH     8

// ============ WDT & STABILITY ============
#define APP_WDT_TIMEOUT_MS      15000
#define APP_HEAP_MIN_WARN_BYTES 30000

// ============ DATA LOGGER (FLASH / MICROSD) ============
// Pilihan backend: RAF_STORAGE_FLASH, RAF_STORAGE_SD_SPI, RAF_STORAGE_AUTO
#define APP_LOGGER_BACKEND        RAF_STORAGE_AUTO
#define APP_LOGGER_PART_LABEL     "storage"
#define APP_LOGGER_FILENAME       "data.log"
#define APP_LOGGER_RINGBUF_BYTES  4096
#define APP_LOGGER_MAX_FILE_BYTES 131072

// ============ BLUETOOTH BLE (NIMBLE) ============
#define APP_BLE_DEVICE_NAME       "RAF-ESP32"
#define APP_BLE_TX_RINGBUF_BYTES  2048

// ============ OTA FIRMWARE UPDATE ============
#define APP_OTA_DEFAULT_URL       "http://192.168.1.100:8080/raf-framework.bin"
#define APP_OTA_TIMEOUT_MS        15000
#define APP_OTA_AUTO_REBOOT       1

// ============ SELF-TEST (compile-time) ============
// Nyalakan sementara untuk verifikasi tanpa hardware, lalu balikkan ke 0
// sebelum rilis. Init-selftest aman: config invalid TIDAK merusak state.
#define APP_ENABLE_INIT_SELFTEST    0
#define APP_ENABLE_EVENT_SELFTEST   0
#define APP_ENABLE_COM_SELFTEST     0
