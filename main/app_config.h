/*
 * app_config.h
 *
 *  RAF Framework - Single Application Configuration
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 *
 *  Contains device identity, feature switches, WiFi/MQTT credentials, topics,
 *  task periods, and application thresholds. Board pin mappings live in bsp_board.h.
 *  Must be pure ASCII so idf.py does not fail on Windows cp1252 consoles.
 */

#pragma once

#include "bsp_board.h"

// ============ DEVICE IDENTITY ============
#define APP_DEVICE_ID "esp32-dev-01-a1b2"
#define APP_DEVICE_MODEL "raf-generic-v1"
#define APP_FW_VERSION "1.0.0"

// ============ COMMUNICATION MASTER SWITCHES (RAF_COM) ============
// Toggle here (app_config.h) to enable/disable features:
#define APP_ENABLE_COM      1   // 1 = raf_com enabled, 0 = entire raf_com disabled
#define APP_ENABLE_MQTT     1   // 1 = MQTT client enabled
#define APP_ENABLE_HEALTH   1   // 1 = JSON health beacon enabled
#define APP_ENABLE_UART     1   // 1 = UART link enabled
#define APP_ENABLE_CAN      1   // 1 = CAN Bus (TWAI) link enabled

// ============ WIFI (STA) ============
// 1 = WiFi enabled. Set 0 for QEMU / RF-less board testing: the WiFi driver
// is not initialized at all, avoiding PHY errors in the emulator.
// Replace these placeholders locally; never commit real WiFi credentials.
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

// Topics - fixed schema so dashboards can subscribe directly
// Note: the IMU and RELAY topics below are [EXAMPLE] entries for the demo.
#define APP_TOPIC_PREFIX "device/" APP_DEVICE_ID
#define APP_TOPIC_IMU APP_TOPIC_PREFIX "/imu"             // [EXAMPLE]
#define APP_TOPIC_RELAY APP_TOPIC_PREFIX "/relay/state"   // [EXAMPLE]
#define APP_TOPIC_HEALTH APP_TOPIC_PREFIX "/health"
#define APP_TOPIC_CMD_RELAY APP_TOPIC_PREFIX "/relay/cmd" // [EXAMPLE]
#define APP_TOPIC_CMD_OTA APP_TOPIC_PREFIX "/cmd/ota"
#define APP_TOPIC_CMD_REBOOT APP_TOPIC_PREFIX "/cmd/reboot"

// ============ TASK PERIODS (ms) ============
#define PERIOD_IMU_MS       100   // [EXAMPLE] IMU sensor
#define PERIOD_LCD_MS       500   // [EXAMPLE] LCD display
#define PERIOD_UART_MS      50
#define PERIOD_RELAY_MS     1000  // [EXAMPLE] relay actuator
#define PERIOD_HEALTH_MS    30000

// ============ THRESHOLDS & BUFFERS ============
#define IMU_ALERT_G         2.5f  // [EXAMPLE] IMU shock threshold
#define BUFFER_SIZE_BYTES   4096
#define BUFFER_TTL_MS       600000
#define CMD_QUEUE_DEPTH     8

// ============ WDT & STABILITY ============
#define APP_WDT_TIMEOUT_MS      15000
#define APP_HEAP_MIN_WARN_BYTES 30000

// ============ DATA LOGGER (FLASH / MICROSD) ============
// Backend options: RAF_STORAGE_FLASH, RAF_STORAGE_SD_SPI, RAF_STORAGE_AUTO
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
// Enable temporarily for hardware-free verification, then set back to 0
// before release. Init-selftest is safe: invalid config NEVER mutates state.
#define APP_ENABLE_INIT_SELFTEST    0
#define APP_ENABLE_EVENT_SELFTEST   0
#define APP_ENABLE_COM_SELFTEST     0
