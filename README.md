# RAF Framework

A 4-layer RTOS application framework for **ESP32** (tested on **ESP32U-WROOM 4 MB**) based on **ESP-IDF 6.0**.
Its goal is simple: developers only need to manage **pins**, **configuration**, and **project logic in `main/`**, without rewriting the scheduler, watchdog, ring buffer, communication drivers, logger, BLE, or OTA from scratch.

```
main/ (User Zone: bsp_board.h + app_config.h + user_app.c)
 └── components/ (Framework Zone - no user edits required)
      ├── raf_app      (opt-in facade raf_services + boot engine + state machine)
      ├── raf_core     (periodic scheduler, jitter/deadline stats, global TWDT)
      ├── raf_utils    (multi-instance ring buffer raf_rb_t, CRC16/32, Kalman 1D)
      ├── raf_com      (event bus, WiFi STA, netmgr, buffer, cmd, MQTT, health, UART/CAN)
      ├── raf_logger   (non-blocking Flash SPIFFS / MicroSD FATFS data logger)
      ├── raf_ble      (non-blocking Bluetooth BLE NimBLE NUS)
      ├── raf_ota      (HTTP/HTTPS OTA + bootloader rollback protection)
      ├── raf_modules  (handle-struct driver examples: Relay, IMU, LCD - safe to delete)
      └── raf_hal      (ESP-IDF hardware isolation: GPIO+ISR, I2C, UART, CAN, Storage, BLE, OTA, sys)
```

---

## 1. 3-Step Quickstart (Ready in < 10 Minutes)

1. **Prepare local configuration** in `main/app_config.h` (or copy from `main/app_config.example.h`):
   ```c
   #define APP_DEVICE_ID      "esp32-dev-01-a1b2"
   #define APP_WIFI_SSID      "YOUR_WIFI_SSID"
   #define APP_WIFI_PASSWORD  "YOUR_WIFI_PASSWORD"
   ```
2. **Adjust board hardware pins** in `main/bsp_board.h` (defaults to ESP32-WROOM-32; enable `#define APP_BOARD_WROVER` if using WROVER PSRAM).
3. **Full Build & Flash** (a full flash is required the first time because it uses the 4 MB `partitions.csv`):
   ```powershell
   .\build.ps1 -p COMx flash monitor
   ```
   *(To build only without flashing: `.\build.ps1 build`)*

### Monitor MQTT Telemetry (Optional)
The default public broker `broker.emqx.io:1883` requires the default EMQX credentials (`-u emqx -P public`):
```powershell
& "C:\Program Files\Mosquitto\mosquitto_sub.exe" -h broker.emqx.io -p 1883 -u emqx -P public -t "device/esp32-dev-01-a1b2/#" -v
```

---

## 2. Requirements & 4 MB Partition Layout

- **ESP-IDF**: **v6.0** (target `esp32`), compatible >= 5.0
- **Flash**: **4 MB** using custom partition table `partitions.csv`:
  - `ota_0`: `0x180000` (1.5 MB)
  - `ota_1`: `0x180000` (1.5 MB)
  - `storage`: `0xE0000` (896 KB SPIFFS for internal flash Data Logger)
  - `nvs` (`0x6000`), `otadata` (`0x2000`), `phy_init` (`0x1000`)
- **FreeRTOS Tick**: `CONFIG_FREERTOS_HZ = 100` (1 tick = 10 ms, so minimum effective task period is 10 ms).

---

## 3. Project Structure (User Zone vs Framework Zone)

```
.
├── CMakeLists.txt              # component whitelist (main, raf_core, raf_app, raf_utils, raf_hal, raf_logger, raf_ble, raf_ota, raf_com, raf_modules)
├── partitions.csv              # 4MB partitions: ota_0 (1.5MB), ota_1 (1.5MB), storage SPIFFS (896KB)
├── sdkconfig                   # ESP-IDF configuration (4MB, NimBLE BLE, HTTP OTA + rollback)
├── main/                       # === USER ZONE (only edit this folder) ===
│   ├── bsp_board.h             # board pinout & address mapping (WROOM / WROVER + SD SPI)
│   ├── app_config.h            # * SINGLE application configuration (WiFi, MQTT, BLE, OTA, Logger)
│   ├── app_config.example.h    # safe template for GitHub (no real credentials)
│   ├── user_app.c / .h         # * USER LOGIC, service opt-in (//), & [EXAMPLE] Relay, IMU, LCD
│   ├── main.c                  # thin boot wrapper -> calls user_app_start()
│   └── CMakeLists.txt
├── components/                 # === FRAMEWORK ZONE (no user edits required) ===
│   ├── raf_hal/                # Layer 1 HAL: GPIO+ISR, shared I2C, UART, CAN(TWAI), Storage, BLE, OTA, sys
│   ├── raf_modules/            # Layer 2 handle-struct example drivers (relay, imu, lcd) - safe to delete
│   ├── raf_core/               # Layer 3 RTOS: scheduler + TWDT + statistics
│   ├── raf_utils/              # Layer 3 Utils: multi-instance ring buffer (raf_rb_t), CRC, Kalman 1D
│   ├── raf_logger/             # Layer 3 Data Logger: non-blocking ringbuf + rotation + Flash/SD read/write
│   ├── raf_ble/                # Layer 3 Bluetooth BLE (NimBLE NUS) + TX ringbuf
│   ├── raf_ota/                # Layer 3 OTA Firmware Update + rollback confirmation
│   ├── raf_com/                # Layer 3 Com: event bus, WiFi, netmgr, buffer, cmd, MQTT, health, link (UART/CAN)
│   └── raf_app/                # Generic boot engine + opt-in facade (raf_services) + app state machine
├── legacy/
│   └── raf_com_legacy/         # legacy raf_com code, NOT built (reference only)
├── examples/
│   ├── hello_module.c          # minimal module template (< 5 minutes)
│   └── test_skeleton.c         # user module unit-test template
└── docs/
    ├── STRUKTUR.md             # 4-layer architecture details & complete API reference
    ├── RTOS_RULES.md           # RTOS rules (R1-R12), event bus (E1-E7), and hardware rules
    ├── GUARANTEES.md           # execution budgets, event bus latency, boot time, worst-case
    ├── FAILURE_MODES.md        # error catalog & troubleshooting matrix
    ├── TESTING.md              # hardware-free testing guide (QEMU/mock) & memory checks
    └── VERSIONING.md           # Semver, stability tiers, NVS v1.1 design
```

---

## 4. Developer Workflow - Cheat Sheet

**You DO NOT NEED to edit files inside `components/`.** All customization for a new project is done in `main/`.

| What Do You Want to Do? | File to Open |
|---|---|
| Change GPIO, I2C, UART, CAN, MicroSD SPI pins, or I2C addresses | `main/bsp_board.h` |
| Change WiFi SSID/Password, MQTT, OTA URL, BLE name, Logger mode, or periods | `main/app_config.h` |
| Enable / disable services (UART/CAN, WiFi/MQTT, Logger, BLE, OTA) | `main/user_app.c` (`user_app_start()`) |
| Remove / replace Relay, IMU, LCD examples & configure Task ID, Core, Priority | `main/user_app.c` (`s_user_modules[]`) |
| Attach an RTOS-safe GPIO interrupt (`raf_app_isr_attach`) | `main/user_app.c` |
| Add a new reusable device driver (optional, handle-struct pattern) | `components/raf_modules/` |

---

## 5. How to Use the 5 Opt-In Services (`raf_services`)

Inside `user_app_start()` in `main/user_app.c`, every service is **opt-in** and independent. Simply **uncomment (`//`)** to enable it, or **comment out (`//`) / delete the line** if not needed:

```c
raf_services_reset();

/* === SELECT FRAMEWORK SERVICES (comment // or delete if unused) === */
(void)raf_service_wired_enable(com_cfg, on_link_rx_line, NULL); /* UART / CAN (C01/C02) */
(void)raf_service_wifi_mqtt_enable(com_cfg);                    /* WiFi + MQTT + Health */
(void)raf_service_logger_enable(&logger_cfg);                   /* Data Logger Flash/SD */
(void)raf_service_ble_enable(&ble_cfg, on_ble_rx_line, NULL);   /* Bluetooth BLE (NimBLE) */
(void)raf_service_ota_enable(&ota_cfg);                         /* OTA + Rollback */

return raf_services_boot(s_user_modules,
                         sizeof(s_user_modules) / sizeof(s_user_modules[0]));
```

* Disabling any service **will not cause compilation errors or boot failures**, and neither the RTOS tasks nor RAM for that service are allocated at boot.
* Calls such as `raf_logger_write()` or `raf_ble_send()` inside sensor tasks automatically become safe *no-ops* when their service is disabled.

> **Honest Note on BLE Flash Footprint:**
> Commenting out `raf_service_ble_enable()` disables the BLE task and runtime RAM, but the **NimBLE binary (~250 KB Flash) is still linked unless `CONFIG_BT_ENABLED` is disabled in `idf.py menuconfig` / `sdkconfig`**. When `CONFIG_BT_ENABLED` is disabled, `raf_hal_ble.c` automatically compiles lightweight stubs (`ESP_ERR_NOT_SUPPORTED`) without errors.

---

## 6. Core Feature Tutorial & Interactive Command Reference

### A. Wired Link: UART <-> CAN Bus (`C01` / `C02` + Auto-Fallback)
* Wired transmission operates **by-request** through a TX Ring Buffer (`raf_rb_t`, 2048 B) and a dedicated TX task (`raf_link_tx`), so RX reading and sensor tasks never block during data bursts.
* Send **`C01`** (over UART or CAN) to activate the **UART** transport (default 115200 bps).
* Send **`C02`** (over UART or CAN) to switch to **CAN Bus (TWAI, 500 kbps)**. If no CAN transceiver is detected or the bus enters `BUS_OFF`, the system automatically **falls back to UART** without data loss.

### B. Modular Data Logger (`Flash SPIFFS` / `MicroSD FATFS` / `AUTO`)
* Choose the storage backend in `main/app_config.h`:
  * `RAF_STORAGE_FLASH`: store to the internal `storage` partition (`/storage/data.log`).
  * `RAF_STORAGE_SD_SPI`: store to a MicroSD card over SPI (`/sdcard/data.log`, pins in `main/bsp_board.h`).
  * `RAF_STORAGE_AUTO`: try mounting MicroSD first; if no SD card is present, automatically fall back to Flash SPIFFS.
* Logging uses `raf_logger_write("TAG", "message")` (non-blocking via 4096 B `raf_rb_t`), with automatic file rotation (`data.log` -> `data.log.bak`) and thread-safe reading (`raf_logger_read_lines`).

### C. Bluetooth BLE (`NimBLE` Nordic UART Service)
* The device advertises under `APP_BLE_DEVICE_NAME` (default `"RAF-ESP32"`).
* Uses **Nordic UART Service (NUS)**:
  * Service UUID: `6E400001-B5A3-F393-E0A9-E50E24DCCA9E`
  * RX Write Characteristic: `6E400002-B5A3-F393-E0A9-E50E24DCCA9E`
  * TX Notify Characteristic: `6E400003-B5A3-F393-E0A9-E50E24DCCA9E`
* **How to test from a phone**: open *nRF Connect* / *Serial Bluetooth Terminal* (BLE) -> connect to `RAF-ESP32` -> enable **Notify** on the TX characteristic -> write text commands (e.g. `STATUS` or `CONFIG`) to the RX characteristic.

### D. OTA Firmware Update + Rollback Protection
* Uses 2 application slots (`ota_0` and `ota_1`, 1.5 MB each) and `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`.
* Once new firmware boots successfully and `raf_ota_init()` is called, the image is automatically confirmed valid (`esp_ota_mark_app_valid_cancel_rollback()`). If the new firmware crashes before confirmation, the ESP-IDF bootloader automatically rolls back to the previous partition.
* OTA download runs in a dedicated task (`raf_ota`) and can be triggered via text command or MQTT topic `device/<id>/cmd/ota`.

### E. Interactive Command Table (Supported on UART, CAN Bus, and BLE)

| Command | Function |
|---|---|
| `C01` | Select **UART** wired transport |
| `C02` | Select **CAN Bus** wired transport (auto-fallback to UART if undetected) |
| `STATUS` / `DATA` | Fetch JSON snapshot of device status, sensors, WiFi/MQTT/BLE, OTA partition, and free heap |
| `CONFIG` | View active services (`wired`, `wifi_mqtt`, `logger`, `ble`, `ota`) and active link |
| `LOG READ` | Read up to 32 lines from the Data Logger file |
| `LOG STATS` | Check Data Logger statistics (`healthy`, `backend`, `queued`, `written`, `drop`, `rot`, `bytes`) |
| `LOG CLEAR` | Delete log files (`data.log` and `data.log.bak`) |
| `OTA` | Start OTA firmware update using `APP_OTA_DEFAULT_URL` |
| `OTA <url>` | Start OTA firmware update from a custom URL (`http://...` or `https://...`) |
| `OTA STATUS` | Check OTA status (`IDLE`/`IN_PROGRESS`/`SUCCESS`/`FAILED`) and active partition |
| `RELAY ON` / `OFF` / `TOGGLE` | Control the example Relay module |
| `STATS` | Print scheduler metrics (`RAF METRICS`) to the serial console |
| `REBOOT` | Restart the ESP32 |

---

## 7. Customization Guide for New Projects

### 1. Removing or Replacing the Relay / IMU / LCD Examples
The **Relay**, **IMU**, and **LCD** modules in `main/user_app.c` and `components/raf_modules/` are **[EXAMPLE]** implementations only:
* **Option A (quick)**: Remove the `[EXAMPLE 1/2/3]` blocks and their entries in `s_user_modules[]` inside `main/user_app.c`.
* **Option B (delete driver files)**: Delete `raf_mod_imu.*` / `raf_mod_lcd.*` / `raf_mod_relay.*` from `components/raf_modules/`. Compilation still succeeds because `raf_modules.h` uses `#if __has_include(...)` and `RAF_HAS_MOD_*` guards.

### 2. Configuring Task ID Order, Priority, Core, and Period
Edit the `s_user_modules[]` array in `main/user_app.c`:
* **Array element order = Task ID** (`#1`, `#2`, `#3`, ...) in `RAF METRICS` logs.
* `.priority`: `RAF_PRIO_BACKGROUND` (1) .. `RAF_PRIO_REALTIME` (5). **Do not use 0.**
* `.core`: `RAF_CORE_0`, `RAF_CORE_1`, or `RAF_CORE_ANY`.
* `.period_ms`: minimum `10` ms (1 tick at `HZ=100`).
* `.deadline_ms`: `0` (disabled) or `<= period_ms`.

### 3. Attaching an RTOS-Safe GPIO Interrupt
`raf_app_isr_init()` is already called automatically at boot. In `main/user_app.c`, simply register a callback (runs safely in the `raf_isr` task context, not a raw ISR):
```c
static void on_button_press(int gpio_num, int level, uint64_t ts_us, void *ctx)
{
    /* safe to call raf_logger_write(), raf_com_link_send(), etc. */
}

/* Attach in your module init function: */
raf_app_isr_attach(PIN_BUTTON, RAF_ISR_NEGEDGE, true, false, on_button_press, NULL);
```

### 4. Adding a New Driver (4-Layer Handle-Struct Pattern)
If you want to add a reusable driver in `components/raf_modules/`:
1. Access peripherals only via `raf_hal_*` (`raf_hal_i2c.h`, `raf_hal_gpio.h`, etc.) -- **never** `#include "driver/..."` or `raf_com.h` inside a driver.
2. Store device state inside a handle struct (e.g., `typedef struct { ... } my_sensor_t;`), not global `static` variables.
3. Provide `my_sensor_configure()`, `my_sensor_init()`, and `my_sensor_read()` functions.

---

## 8. Critical Rules & Pitfalls (Must Follow)

1. **`.c`/`.h` files must be pure ASCII.** Avoid Unicode characters such as em-dashes, arrows, or symbols in source files so the Windows console (`cp1252`) does not crash during compilation. Do not use an editor's *convert to uppercase* feature (`#DEFINE`, `0X27` are invalid).
2. **Never commit real WiFi credentials.** Fill `main/app_config.h` locally only and verify `git diff` is clean before `push` (use `main/app_config.example.h` as the template reference).
3. **Task and event bus callbacks must not block for long.** While a callback is stalled, TWDT is not fed and task scheduling is disrupted. `raf_com_event` subscribers must take `< 100 us` (see `docs/RTOS_RULES.md`).
4. **Avoid `malloc`/`free` inside task loops.** Use static buffers, object pools, or `raf_rb_t` to prevent long-term *heap fragmentation*.
5. **The framework owns the global TWDT.** Do not call `esp_task_wdt_init()` or `esp_task_wdt_add()` manually in user modules.
6. **Task name length limit**: maximum 15 characters (`RAF_CONFIG_TASK_NAME_MAX_LEN=16` including NUL). Default stack size is `3072` bytes (or `>= 2048` bytes).
7. **QEMU (optional)**: The QEMU emulator does not emulate WiFi/BT PHY; set `APP_ENABLE_WIFI 0` and disable BLE when testing boot in the emulator, then restore them before flashing to a physical board.

---

## 9. Component Status & Production Readiness

| Component | Layer | Status |
|---|---|---|
| `raf_hal` | Layer 1 (HAL) | Ready (`gpio`+ISR, shared `i2c`, `uart`, `can` TWAI, `storage` Flash/SD, `ble` NimBLE, `ota`+rollback, `sys`) |
| `raf_modules` | Layer 2 (Drivers) | Ready (`raf_relay_t`, `raf_imu_t`, `raf_lcd_t` handle-struct plug-and-play examples) |
| `raf_core` | Layer 3 (RTOS) | Ready (periodic scheduler, jitter/overrun/deadline metrics, TWDT auto-expand, lifecycle restart) |
| `raf_utils` | Layer 3 (Utils) | Ready (multi-instance `raf_rb_t` + backward-compatible `raf_ringbuf`, CRC16/32, Kalman 1D) |
| `raf_com` | Layer 3 (Com) | Ready (event bus, WiFi STA, netmgr 2-60s backoff, offline buffer, cmd dispatcher, MQTT+LWT, health JSON, UART+CAN link router) |
| `raf_logger` | Layer 3 (Storage) | Ready (non-blocking ring buffer writer, file rotation, thread-safe Flash & SD Card read/clear) |
| `raf_ble` | Layer 3 (BLE) | Ready (NimBLE GATT NUS, non-blocking TX ring buffer, RX callback) |
| `raf_ota` | Layer 3 (OTA) | Ready (HTTP/HTTPS OTA background task + rollback auto-confirm) |
| `raf_app` | Layer 4 (Engine) | Ready (generic boot engine, opt-in facade `raf_services`, app state machine) |

Detailed RTOS contracts, per-component APIs, and troubleshooting guides are available in `docs/STRUKTUR.md`, `docs/RTOS_RULES.md`, `docs/GUARANTEES.md`, `docs/FAILURE_MODES.md`, and `docs/TESTING.md`.
