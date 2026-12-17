/*
 * bsp_board.h
 *
 *  RAF BSP - Board Pinout and Hardware Mapping (ESP32 WROOM / WROVER)
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 *
 *  Layer 2 (BSP): mendefinisikan koneksi fisik board (pin GPIO, bus I2C,
 *  UART, CAN, alamat perangkat) terpisah dari konfigurasi logika aplikasi.
 *  Pin LCD, IMU, dan Relay di bawah adalah [CONTOH] dan bebas diubah/hapus.
 */

#pragma once

#include "raf_hal_i2c.h"

// ============ TARGET BOARD ============
// v1.0 default: ESP32-WROOM-32.
// Untuk WROVER (PSRAM memakai GPIO 16/17) aktifkan APP_BOARD_WROVER;
// pin LCD otomatis pindah ke 21/22.
// #define APP_BOARD_WROVER

// ============ [CONTOH] BUS I2C 0 (LCD) - hapus/ganti sesuai proyek ============
#define I2C_PORT_LCD        RAF_HAL_I2C_PORT_0
#if defined(APP_BOARD_WROVER)
// WROVER: GPIO 16/17 dipakai PSRAM. LCD pindah ke 21/22.
#define PIN_LCD_SDA         22
#define PIN_LCD_SCL         21
#else
// WROOM: default v1.0
#define PIN_LCD_SDA         17
#define PIN_LCD_SCL         16
#endif
#define LCD_I2C_ADDR        0x27
#define LCD_COLS            16
#define LCD_ROWS            2

// ============ [CONTOH] BUS I2C 1 (IMU) - hapus/ganti sesuai proyek ============
#define I2C_PORT_IMU        RAF_HAL_I2C_PORT_1
#define PIN_IMU_SDA         14
#define PIN_IMU_SCL         27
#define IMU_I2C_ADDR        0x68

// ============ UART ============
#define PIN_UART_RX         5
#define PIN_UART_TX         18
#define UART_PORT_NUM       1
#define UART_BAUD           115200

// ============ CAN BUS (TWAI) ============
#define PIN_CAN_TX          25
#define PIN_CAN_RX          26
#define CAN_BITRATE_KBPS    500
#define CAN_TX_ID           0x120
#define CAN_RX_ID           0x121

// ============ [CONTOH] RELAY (TUNGGAL) - hapus/ganti sesuai proyek ============
#define PIN_RELAY           4
#define RELAY_ACTIVE_LEVEL  1   // 1=active-high, 0=active-low (pull-down 10k)

// ============ MICROSD SPI (DATA LOGGER OPSIONAL) ============
// Dipakai saat APP_LOGGER_BACKEND = RAF_STORAGE_SD_SPI atau RAF_STORAGE_AUTO
#define PIN_SD_MOSI         23
#define PIN_SD_MISO         19
#define PIN_SD_SCLK         32
#define PIN_SD_CS           33
#define SD_MAX_FREQ_KHZ     10000

// ============ GUARDRAIL BENTROK PIN (COMPILE-TIME) ============
#if (PIN_UART_TX == PIN_UART_RX) || (PIN_CAN_TX == PIN_CAN_RX)
#error "Pin TX dan RX pada UART atau CAN tidak boleh sama"
#endif
#if (PIN_UART_TX == PIN_CAN_TX) || (PIN_UART_TX == PIN_CAN_RX) || \
    (PIN_UART_RX == PIN_CAN_TX) || (PIN_UART_RX == PIN_CAN_RX)
#error "Pin UART bentrok dengan pin CAN Bus di bsp_board.h"
#endif
#if (PIN_SD_MOSI == PIN_UART_TX) || (PIN_SD_MOSI == PIN_UART_RX) || \
    (PIN_SD_MISO == PIN_UART_TX) || (PIN_SD_MISO == PIN_UART_RX) || \
    (PIN_SD_SCLK == PIN_UART_TX) || (PIN_SD_SCLK == PIN_UART_RX) || \
    (PIN_SD_CS   == PIN_UART_TX) || (PIN_SD_CS   == PIN_UART_RX) || \
    (PIN_SD_MOSI == PIN_CAN_TX)  || (PIN_SD_MOSI == PIN_CAN_RX)  || \
    (PIN_SD_MISO == PIN_CAN_TX)  || (PIN_SD_MISO == PIN_CAN_RX)  || \
    (PIN_SD_SCLK == PIN_CAN_TX)  || (PIN_SD_SCLK == PIN_CAN_RX)  || \
    (PIN_SD_CS   == PIN_CAN_TX)  || (PIN_SD_CS   == PIN_CAN_RX)
#error "Pin MicroSD SPI bentrok dengan pin UART atau CAN Bus di bsp_board.h"
#endif
