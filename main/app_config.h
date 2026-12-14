// main/app_config.h  - SATU-SATUNYA FILE KONFIGURASI
//
// Semua credential, pin, perioda, dan threshold ada di sini.
// Framework (components/raf_*) TIDAK boleh meng-include file ini.
// main.c yang membaca file ini lalu mengisi struct raf_com_cfg_t.
//
// PENTING:
//   - File ini WAJIB ASCII murni (tanpa em dash, bintang, omega, dsb).
//     Karakter non-ASCII membuat idf.py crash di console Windows cp1252
//     saat mencetak baris error compiler.
//   - Jangan pakai fitur editor "convert to uppercase". Preprocessor
//     C case-sensitive: #DEFINE / #IF / 0X27 invalid.
//
// CATATAN HARDWARE:
//   - GPIO 4  (relay)  : pull-down 10k ohm ke GND WAJIB, relay OFF saat boot
//   - GPIO 5  (UART RX): strapping pin, pull-up 10k ohm WAJIB
//   - I2C SDA/SCL      : pull-up 4.7k ohm ke 3V3
//   - Gunakan modul relay dengan optocoupler, bukan coil langsung

#pragma once

// ============ TARGET BOARD ============
// v1.0 default: ESP32-WROOM-32.
// Untuk WROVER (PSRAM memakai GPIO 16/17) aktifkan APP_BOARD_WROVER;
// pin LCD otomatis pindah ke 21/22.
// #define APP_BOARD_WROVER

// ============ IDENTITAS DEVICE ============
#define APP_DEVICE_ID              "esp32-dev-01-a1b2"
#define APP_DEVICE_MODEL           "raf-generic-v1"
#define APP_FW_VERSION             "1.0.0"

// ============ WIFI (STA) ============
// 1 = WiFi aktif. Set 0 untuk uji QEMU / board tanpa RF: driver WiFi
// tidak di-init sama sekali, sehingga tidak ada error PHY di emulator.
// Ganti placeholder ini secara lokal; jangan commit kredensial WiFi asli.
#define APP_ENABLE_WIFI            1
#define APP_WIFI_SSID              "RUMAH KITA 4G"
#define APP_WIFI_PASSWORD          "EKAGUNAPUTRA03"
#define APP_WIFI_RETRY_MAX         20
#define APP_WIFI_RETRY_DELAY_MS    2000

// ============ MQTT ============
#define APP_MQTT_URI               "mqtt://broker.emqx.io:1883"
#define APP_MQTT_USER              "emqx"
#define APP_MQTT_PASS              "public"
#define APP_MQTT_KEEPALIVE_S       60
#define APP_MQTT_LWT_TOPIC         "device/" APP_DEVICE_ID "/online"
#define APP_MQTT_LWT_OFFLINE       "0"
#define APP_MQTT_LWT_ONLINE        "1"

// Topik - skema tetap supaya dashboard tinggal subscribe
#define APP_TOPIC_PREFIX           "device/" APP_DEVICE_ID
#define APP_TOPIC_IMU              APP_TOPIC_PREFIX "/imu"
#define APP_TOPIC_RELAY            APP_TOPIC_PREFIX "/relay/state"
#define APP_TOPIC_HEALTH           APP_TOPIC_PREFIX "/health"
#define APP_TOPIC_CMD_RELAY        APP_TOPIC_PREFIX "/relay/cmd"
#define APP_TOPIC_CMD_REBOOT       APP_TOPIC_PREFIX "/cmd/reboot"

// ============ PIN - I2C BUS 0 (LCD) ============
#if defined(APP_BOARD_WROVER)
// WROVER: GPIO 16/17 dipakai PSRAM. LCD pindah ke 21/22.
#define PIN_LCD_SDA                22
#define PIN_LCD_SCL                21
#else
// WROOM: default v1.0
#define PIN_LCD_SDA                17
#define PIN_LCD_SCL                16
#endif
#define LCD_I2C_ADDR               0x27     // coba 0x3F kalau kosong
#define LCD_COLS                   16
#define LCD_ROWS                   2

// ============ PIN - I2C BUS 1 (IMU) ============
#define PIN_IMU_SDA                14
#define PIN_IMU_SCL                27
#define IMU_I2C_ADDR               0x68     // MPU6050 default

// ============ PIN - UART ============
#define PIN_UART_RX                5        // pull-up 10k ohm wajib (strapping)
#define PIN_UART_TX                18
#define UART_PORT_NUM              1
#define UART_BAUD                  115200

// ============ PIN - RELAY (TUNGGAL) ============
#define PIN_RELAY                  4
#define RELAY_ACTIVE_LEVEL         1        // 1=active-high, 0=active-low
                                            // wajib pull-down 10k ohm ke GND

// ============ PERIODA TASK (ms) ============
#define PERIOD_IMU_MS              100
#define PERIOD_LCD_MS              500
#define PERIOD_UART_MS             50
#define PERIOD_RELAY_MS            1000
#define PERIOD_HEALTH_MS           30000

// ============ THRESHOLD & BUFFER ============
#define IMU_ALERT_G                2.5f     // alert kalau |a| > 2.5g
#define BUFFER_SIZE_BYTES          4096     // offline buffer
#define BUFFER_TTL_MS              600000   // 10 menit
#define CMD_QUEUE_DEPTH            8        // queue perintah

// ============ WDT & STABILITY ============
#define APP_WDT_TIMEOUT_MS         15000
#define APP_HEAP_MIN_WARN_BYTES    30000

// ============ SELF-TEST (compile-time) ============
// Nyalakan sementara untuk verifikasi tanpa hardware, lalu balikkan ke 0
// sebelum rilis. Init-selftest aman: config invalid TIDAK merusak state.
#define APP_ENABLE_INIT_SELFTEST   0
#define APP_ENABLE_EVENT_SELFTEST  0
#define APP_ENABLE_COM_SELFTEST    0    // Fase 3b buffer + 3c cmd
