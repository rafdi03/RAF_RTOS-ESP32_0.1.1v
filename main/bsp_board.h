/*
 * bsp_board.h
 *
 *  RAF BSP - Board Pinout and Hardware Mapping (ESP32 WROOM / WROVER)
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 *
 *  Layer 2 (BSP): defines physical board connections (GPIO pins, I2C buses,
 *  UART, CAN, device addresses) separate from application logic configuration.
 *  The LCD, IMU, and Relay pins below are [EXAMPLE] entries and may be changed/deleted.
 */

#pragma once

#include "raf_hal_i2c.h"

// ============ TARGET BOARD ============
// v1.0 default: ESP32-WROOM-32.
// For WROVER (PSRAM uses GPIO 16/17) enable APP_BOARD_WROVER;
// LCD pins automatically move to 21/22.
// #define APP_BOARD_WROVER

// ============ [EXAMPLE] I2C BUS 0 (LCD) - remove/replace per project ============
#define I2C_PORT_LCD        RAF_HAL_I2C_PORT_0
#if defined(APP_BOARD_WROVER)
// WROVER: GPIO 16/17 are used by PSRAM. LCD moves to 21/22.
#define PIN_LCD_SDA         22
#define PIN_LCD_SCL         21
#else
// WROOM: v1.0 default
#define PIN_LCD_SDA         17
#define PIN_LCD_SCL         16
#endif
#define LCD_I2C_ADDR        0x27
#define LCD_COLS            16
#define LCD_ROWS            2

// ============ [EXAMPLE] I2C BUS 1 (IMU) - remove/replace per project ============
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

// ============ [EXAMPLE] RELAY (SINGLE) - remove/replace per project ============
#define PIN_RELAY           4
#define RELAY_ACTIVE_LEVEL  1   // 1=active-high, 0=active-low (10k pull-down)

// ============ MICROSD SPI (OPTIONAL DATA LOGGER) ============
// Used when APP_LOGGER_BACKEND = RAF_STORAGE_SD_SPI or RAF_STORAGE_AUTO
#define PIN_SD_MOSI         23
#define PIN_SD_MISO         19
#define PIN_SD_SCLK         32
#define PIN_SD_CS           33
#define SD_MAX_FREQ_KHZ     10000

// ============ PIN CONFLICT GUARDRAILS (COMPILE-TIME) ============
#if (PIN_UART_TX == PIN_UART_RX) || (PIN_CAN_TX == PIN_CAN_RX)
#error "TX and RX pins for UART or CAN must not be identical"
#endif
#if (PIN_UART_TX == PIN_CAN_TX) || (PIN_UART_TX == PIN_CAN_RX) || \
    (PIN_UART_RX == PIN_CAN_TX) || (PIN_UART_RX == PIN_CAN_RX)
#error "UART pins conflict with CAN Bus pins in bsp_board.h"
#endif
#if (PIN_SD_MOSI == PIN_UART_TX) || (PIN_SD_MOSI == PIN_UART_RX) || \
    (PIN_SD_MISO == PIN_UART_TX) || (PIN_SD_MISO == PIN_UART_RX) || \
    (PIN_SD_SCLK == PIN_UART_TX) || (PIN_SD_SCLK == PIN_UART_RX) || \
    (PIN_SD_CS   == PIN_UART_TX) || (PIN_SD_CS   == PIN_UART_RX) || \
    (PIN_SD_MOSI == PIN_CAN_TX)  || (PIN_SD_MOSI == PIN_CAN_RX)  || \
    (PIN_SD_MISO == PIN_CAN_TX)  || (PIN_SD_MISO == PIN_CAN_RX)  || \
    (PIN_SD_SCLK == PIN_CAN_TX)  || (PIN_SD_SCLK == PIN_CAN_RX)  || \
    (PIN_SD_CS   == PIN_CAN_TX)  || (PIN_SD_CS   == PIN_CAN_RX)
#error "MicroSD SPI pins conflict with UART or CAN Bus pins in bsp_board.h"
#endif
