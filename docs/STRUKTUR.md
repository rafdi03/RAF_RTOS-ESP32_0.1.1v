# RAF Framework Structure & API

This document describes the contents of `C:\Project_ESP` as-is (after the v1.0 fixes),
so team members can use it immediately without reading all of the source code.

---

## 1. Module Map & 4-Layer Architecture

```
Layer 4 (Application / Domain Logic):
  main/ (bsp_board.h + app_config.h + user_app.c [opt-in services + EXAMPLE Relay/IMU/LCD] + main.c)
   └── raf_app (raf_app_runner.c + raf_services.c: generic boot engine, opt-in facade, app state machine)

Layer 3 (Middleware / Service / RTOS):
  raf_core     -> scheduler, jitter/deadline statistics, TWDT
  raf_utils    -> multi-instance ring buffer (raf_rb_t), CRC, 1D Kalman
  raf_logger   -> non-blocking data logger (raf_rb_t) + file rotation + Flash/SD read/write
  raf_ble      -> Bluetooth BLE (NimBLE NUS) + non-blocking TX ring buffer
  raf_ota      -> non-blocking OTA firmware update + rollback protection
  raf_com      -> event bus, WiFi, netmgr, offline buffer, cmd, MQTT, health, link router (UART/CAN)

Layer 2 (BSP & Device Drivers - Handle Struct):
  main/bsp_board.h -> board pinout & address mapping (WROOM / WROVER + SD SPI)
  raf_modules      -> independent example drivers (raf_relay_t, raf_imu_t, raf_lcd_t) ready to remove/replace

Layer 1 (Hardware / MCU & HAL):
  raf_hal          -> GPIO+ISR, shared I2C, UART, CAN(TWAI), Storage(SPIFFS/SD), BLE, OTA, sys abstraction
```

- **`main/` (User Zone)** contains `bsp_board.h` (physical board pinout), `app_config.h` (application configuration & feature switches; template `app_config.example.h` available), `user_app.c` (project logic & `[EXAMPLE]` Relay/IMU/LCD that can be freely removed/replaced), and `main.c` (`user_app_start()`).
- **`components/raf_hal/`** isolates all ESP-IDF peripheral drivers (`driver/gpio.h`, `driver/i2c_master.h`, `driver/uart.h`, `esp_twai.h`, `esp_timer.h`, `esp_system.h`).
- **`components/raf_modules/`** contains device drivers using the *handle struct* pattern (`*_configure`, `*_init`, `*_read`/`*_set`) with `file(GLOB)` and `#if __has_include`, with no dependencies on `raf_com` or `driver/*`.
- **`components/raf_app/src/raf_app_runner.c`** is a **generic boot engine** that has no knowledge of specific sensors/actuators and only runs:
  1. Communication (`raf_com_init` / `raf_com_start` when `APP_ENABLE_COM = 1`).
  2. RTOS-safe GPIO interrupt dispatcher (`raf_app_isr_init` via `raf_hal`).
  3. Scheduler & **TWDT** (`raf_init` / `raf_start`) for the user module table from `main/user_app.c`.

---

## 2. `raf_core`

### 2.1 `raf_config.h` — compile-time configuration

All values use the `#ifndef` pattern so they can be overridden via build flags or
`target_compile_definitions()`.

| Macro | Default | Description |
|---|---:|---|
| `RAF_CONFIG_MAX_TASKS` | 32 | Maximum tasks (valid 1..64) |
| `RAF_CONFIG_TASK_NAME_MAX_LEN` | 16 | Including NUL (valid 8..64) |
| `RAF_CONFIG_DEFAULT_STACK_SIZE` | 3072 | Stack when `stack_size == 0` (valid 2048..16384) |
| `RAF_CONFIG_WDT_ENABLED` | 1 | Enable TWDT |
| `RAF_CONFIG_WDT_TIMEOUT_MS` | 12000 | Initial timeout |
| `RAF_CONFIG_WDT_AUTO_EXPAND` | 1 | Auto-expand timeout |
| `RAF_CONFIG_WDT_GRACE_MARGIN_MS` | 3000 | Auto-expand margin |
| `RAF_CONFIG_WDT_TRIGGER_PANIC` | 1 | WDT timeout -> panic/reboot |
| `RAF_CONFIG_WDT_IDLE_CORE_MASK` | 0 | Bitmask of cores whose idle tasks are also watched |

Values outside the valid range produce a compile-time `#error`.

### 2.2 State lifecycle

```
UNINITIALIZED --raf_init()--> INITIALIZED --register--> REGISTERING --raf_start()--> RUNNING
                                                                         |
                                                                    raf_stop()
                                                                         v
                                                                    STOPPED --raf_init()--> INITIALIZED ...
```

`ERROR`: occurs if mutex creation fails, WDT configuration fails, or task creation
fails mid-way through `raf_start()`. Cannot recover from `ERROR` without a reset.

### 2.3 `raf_task_config_t`

| Field | Required | Default | Notes |
|---|---|---|---|
| `name` | yes | — | max 15 effective characters |
| `period_ms` | yes | — | must be >= 1 tick (10 ms at HZ=100) |
| `phase_ms` | no | 0 | initial delay, for staggered boot |
| `deadline_ms` | no | 0 | 0 = unchecked; must be <= `period_ms` |
| `priority` | no | 0 -> must be valid | 1..5 |
| `core` | no | 0 (`RAF_CORE_0`) | use `RAF_CORE_ANY` to leave unpinned |
| `stack_size` | no | 0 (-> 3072) | 0 or >= 2048 |
| `callback` | yes | — | called every period |
| `arg` | no | NULL | passed to callback |
| `enabled_on_boot` | no | false | false = task is created but callback is skipped |

Important note: a value of 0 in `priority` and `core` is **not** an "automatic default".
`priority = 0` is rejected by validation; `core = 0` means the task is pinned to core 0.
Always set them explicitly (`RAF_PRIO_MID`, `RAF_CORE_ANY`, etc.).

### 2.4 Statistics (`raf_task_stats_t`)

| Field | Meaning |
|---|---|
| `execution_count` | number of times the callback has executed |
| `execution_overruns` | number of executions whose duration > `deadline_ms` |
| `deadline_misses` | number of executions that finished after `expected + deadline_ms` |
| `missed_periods` | number of skipped periods (wake-up delayed >= 1 period) |
| `min/max/avg/last_exec_us` | callback duration (microseconds) |
| `max_jitter_us` | absolute difference between actual start time and scheduled time |
| `stack_high_water` | minimum remaining stack in **bytes** (in ESP-IDF `StackType_t` = `uint8_t`) |

When `missed_periods` is detected, the schedule is resynced (it does not catch up
with a burst of executions).

### 2.5 Task wrapper behavior

1. Delay `phase_ms` (once).
2. Register with TWDT (`esp_task_wdt_add`).
3. Loop:
   - read `enabled`, `period_ms`, `deadline_ms` under the slot mutex
   - enable/disable transition -> reset schedule & `expected_us`
   - if enabled: measure callback duration, compute jitter/overrun/deadline miss
   - reset TWDT
   - wait until the next scheduled tick (split into 100 ms chunks so `raf_stop()`
     remains responsive)
   - detect missed periods, resync if needed
4. When `raf_stop()` is requested: exit loop, `esp_task_wdt_delete(NULL)`,
   set `handle = NULL`, `vTaskDelete(NULL)`.

### 2.6 API

```c
/* Lifecycle */
esp_err_t raf_init(void);
esp_err_t raf_task_register(const raf_task_config_t *cfg, raf_task_id_t *out_id);
esp_err_t raf_start(void);
esp_err_t raf_stop(void);
raf_scheduler_state_t raf_get_state(void);

/* Lookup */
size_t    raf_get_task_count(void);
esp_err_t raf_get_task_id_by_name(const char *name, raf_task_id_t *out_id);

/* Runtime control */
esp_err_t raf_task_enable(raf_task_id_t id);
esp_err_t raf_task_disable(raf_task_id_t id);
esp_err_t raf_task_enable_by_name(const char *name);
esp_err_t raf_task_disable_by_name(const char *name);
esp_err_t raf_task_set_period(raf_task_id_t id, uint32_t period_ms);
esp_err_t raf_task_get_config(raf_task_id_t id, raf_task_config_t *out_cfg);

/* Statistics */
esp_err_t raf_task_get_stats(raf_task_id_t id, raf_task_stats_t *out);
esp_err_t raf_task_get_stats_by_name(const char *name, raf_task_stats_t *out);
esp_err_t raf_reset_metrics(raf_task_id_t id);
esp_err_t raf_reset_all_metrics(void);
void      raf_print_stats(void);
```

`raf_stop()`:
- only valid while `RUNNING`; returns `ESP_ERR_INVALID_STATE` if called
  from inside a framework task callback (self-deletion is disallowed).
- waits for all tasks to exit, timeout `max_period + 1000 ms`.
- on success: all slots are cleared, mutexes are deleted, state becomes `STOPPED`,
  and `raf_init()` may be called again.
- on timeout: `ESP_ERR_TIMEOUT`, state remains `RUNNING` (an overly long callback
  is blocking task exit).

---

## 3. `raf_app`

```c
typedef struct {
    const char        *name;
    esp_err_t        (*init)(void);   /* optional */
    raf_task_config_t  task;          /* task.callback == NULL -> not registered */
    bool               required;
} raf_module_t;

esp_err_t raf_app_register_modules(const raf_module_t *modules, size_t count);
esp_err_t raf_app_register_modules_ex(const raf_module_t *modules, size_t count,
                                      raf_task_id_t *ids_out, size_t ids_capacity,
                                      size_t *registered_out);
```

Per-module flow:
1. `init` is called if non-NULL.
   - failed + `required` -> entire process aborts, error returned.
   - failed + optional -> module is skipped (its task is not registered).
2. `task.callback != NULL` -> `raf_task_register()`. `task.name` must be populated.
3. A module may be init-only (callback NULL) or task-only (init NULL).

`_ex` returns the task ID per module (in the same order as the array), so the application
does not need to look up IDs by name. Slots without a task are populated with
`RAF_TASK_INVALID_ID`.

---

## 4. `raf_utils`

### 4.1 Ring buffer (`raf_ringbuf.h`)

Single global instance, `RINGBUF_TYPE_NOSPLIT`, default 2048 bytes.

```c
esp_err_t raf_ringbuf_init(size_t size);       // 0 = default; idempotent
void      raf_ringbuf_deinit(void);            // reset statistics
bool      raf_ringbuf_is_ready(void);

bool      raf_ringbuf_send(const void *data, size_t len, uint32_t wait_ms);
bool      raf_ringbuf_send_from_isr(const void *data, size_t len,
                                    BaseType_t *px_high_prio_woken);
void     *raf_ringbuf_receive(size_t *item_size, uint32_t wait_ms);
void      raf_ringbuf_free(void *item);        // REQUIRED after receive

raf_ringbuf_stats_t raf_ringbuf_get_stats(void);
void      raf_ringbuf_reset_stats(void);
void      raf_ringbuf_print_stats(void);
```

Ownership & thread-safety rules:
- `init`/`deinit` are **not** thread-safe: call from a single location (ideally module init
  before `raf_start()`), never from two tasks.
- `send` / `send_from_isr` / `receive` are safe to call from multiple tasks (guaranteed
  by the FreeRTOS ring buffer implementation).
- The item returned by `receive` is a pointer to internal ring buffer memory; it **must**
  be returned via `raf_ringbuf_free()`. Forgetting to free = buffer fills up quickly.
- Statistics `total_sent/total_received/dropped_packets` use atomic builtins.

Binary packet structure: `raf_packet_t` (packed) — preamble `0xAA`, `msg_type`,
`payload_len`, `payload[64]`, `crc16`.

### 4.2 CRC

```c
uint16_t raf_crc16(const void *data, size_t len);          // esp_rom_crc16_le
uint32_t raf_crc32(const void *data, size_t len);          // esp_rom_crc32_le
bool     raf_verify_crc16(const void *data, size_t len, uint16_t expected);
bool     raf_verify_crc32(const void *data, size_t len, uint32_t expected);
```

### 4.3 1D Kalman

```c
void  raf_kalman1d_init(raf_kalman1d_t *kf, float Q, float R, float x0);
void  raf_kalman1d_reset(raf_kalman1d_t *kf);
float raf_kalman1d_update(raf_kalman1d_t *kf, float measurement);
```

- `Q` = process noise, `R` = measurement noise. `R` is clamped to a minimum of `1e-6` to prevent
  division by zero.
- `reset()` restores `initialized = false` and `P = 1`; the value `x` is preserved.
- Update: `P += Q`, `K = P/(P+R)`, `x += K*(z-x)`, `P = (1-K)*P`.

---

## 5. `raf_com` — status

**Active and built** since Phase 1. Event bus Phase 2a, WiFi Phase 2b, netmgr
Phase 2c, offline buffer Phase 3b, command dispatcher Phase 3c (13 Dec 2026).
Legacy code was moved to `legacy/raf_com_legacy/` and is excluded from the build.

Current contents:

```
components/raf_com/
├── CMakeLists.txt               # explicit SRCS (not SRC_DIRS)
├── include/
│   ├── raf_com.h                # umbrella header
│   ├── raf_com_types.h          # state/cfg/status + state contract
│   ├── raf_com_event.h          # event bus + B1 subscriber rules
│   ├── raf_com_wifi.h           # WiFi STA (event publisher only)
│   ├── raf_com_netmgr.h         # sole owner of connection state
│   ├── raf_com_buffer.h         # offline buffer + transport sink
│   ├── raf_com_cmd.h            # command dispatcher + subscribe fn
│   ├── raf_com_mqtt.h           # MQTT transport (buffer sink, cmd subscribe)
│   ├── raf_com_health.h         # health beacon (JSON snapshot every N ms)
│   ├── raf_com_uart.h           # non-blocking UART via raf_hal_uart
│   ├── raf_com_can.h            # non-blocking CAN (TWAI) via raf_hal_can
│   └── raf_com_link.h           # UART <-> CAN link router (C01/C02 + TX ringbuf)
└── src/
    ├── raf_com.c                # lifecycle + validation + status + raf_com_publish
    ├── raf_com_event.c          # queue 64, dispatcher task, recent 256
    ├── raf_com_wifi.c           # NVS/netif/event loop/WiFi driver
    ├── raf_com_netmgr.c         # state machine task + backoff
    ├── raf_com_buffer.c         # fixed-entry queue + flush task
    ├── raf_com_cmd.c            # command queue + dispatcher task
    ├── raf_com_mqtt.c           # esp_mqtt client, LWT, event -> buffer/cmd
    ├── raf_com_health.c         # JSON snapshot task
    ├── raf_com_uart.c           # UART RX task
    ├── raf_com_can.c            # CAN RX task (8-byte TX segmentation)
    └── raf_com_link.c           # raf_rb_t TX ringbuf + UART/CAN auto-fallback
```

What is already functional:

- `raf_com_init(&cfg)` - validation, save config, event bus, WiFi driver
  (not yet connected), netmgr subscriber, buffer queue, command table, UART, CAN, and link router.
  Invalid config -> `INVALID_ARG`, state remains `UNINITIALIZED`.
- `raf_com_start()` - event bus -> buffer -> cmd -> WiFi `esp_wifi_start()` ->
  netmgr -> MQTT client -> health -> UART -> CAN -> link router.
- `raf_com_stop()` - link -> CAN -> UART -> netmgr -> WiFi -> MQTT -> cmd -> buffer -> health -> event bus -> release resources; `STOPPED` (terminal), independent from `raf_stop()`.
- `raf_com_link_send()` / `raf_com_link_select()` - non-blocking transmit via `raf_rb_t`, commands `C01` (UART) / `C02` (CAN Bus), plus auto-fallback to UART if CAN is undetected / `BUS_OFF`.
- `raf_com_get_state()` / `raf_com_get_status()` — safe snapshot;
  `wifi_connected` from driver status, `buffer_count` from queue depth.
- `raf_com_get_config()` — `const` pointer; `raf_com_get_config_copy()`.
- `raf_com_event_publish()` / `_isr()` — non-blocking, only while bus is RUNNING.
- `raf_com_event_subscribe()` — only before `raf_com_start()`.
- `raf_com_buffer_*` — non-blocking push, overflow drops oldest item, TTL,
  sink invoked from `raf_buf` task.
- `raf_com_cmd_*` — register before start, `queue_push` from MQTT handler,
  handler invoked from `raf_cmd` task, resubscribe on
  `MQTT_CONNECTED`.
- `raf_com_mqtt_*` — MQTT client (LWT from config), buffer sink via
  `raf_com_mqtt_publish_now()`, cmd subscribe fn via `raf_com_mqtt_subscribe()`,
  `MQTT_EVENT_DATA` pushed to cmd queue, event bus `RAF_EV_MQTT_CONNECTED`/
  `RAF_EV_MQTT_DISCONNECTED`.
- `raf_com_publish(topic, data, qos)` — publish to MQTT; if MQTT is not yet
  connected, item enters the offline buffer (fallback).
- `raf_com_health_*` — `raf_health` task publishes a JSON snapshot
  (uptime, heap, RSSI, WiFi/MQTT connection, buffer/command counts, last_error)
  to the topic configured in `raf_com_cfg_t.health`; low heap warning triggers
  event `RAF_EV_HEALTH_WARN`.
- `raf_com_event_recent()` / `_dump_recent()` / `_get_stats()` — diagnostics.
- `raf_com_wifi_get_status()` — `connected`, `rssi`, connect/disconnect counts,
  last reason.
- `raf_com_netmgr_is_online()` / `raf_com_netmgr_get_status()` — state
  `IDLE/CONNECTING/ONLINE/BACKOFF`, retry, backoff.

Binding division of responsibilities:

| Module | Allowed | Prohibited |
|---|---|---|
| `raf_com_wifi.c` | publish `WIFI_STARTED/UP/DOWN`, read status | calling `esp_wifi_connect()`, counting retries |
| `raf_com_netmgr.c` | calling `esp_wifi_connect()`, managing backoff, publishing `NET_UP/DOWN` | other network I/O, parsing |
| `raf_com_mqtt.c` | `raf_com_mqtt_publish_now()` (buffer sink), `raf_com_mqtt_subscribe()` (cmd subscribe), LWT, pushing `MQTT_EVENT_DATA` to cmd queue | calling `esp_wifi_connect()`, counting retries, payload parsing |
| event bus subscriber | setting bits / sending to queue with timeout 0 | blocking, heavy logging, I/O |

Critical contract: **all publish/subscribe calls fail with
`ESP_ERR_INVALID_STATE` when state is not `RUNNING`.** Subscriber rules
(non-blocking, < 100 µs) are in `raf_com_event.h` and `docs/RTOS_RULES.md` (E1-E7).

All core communication features (Phases 1-3d + UART/CAN link router) are active. HTTP diagnostics are reserved for future development.

QEMU note: the emulator lacks a WiFi/BT PHY, so set `APP_ENABLE_WIFI 0` and disable BLE during `idf.py qemu`. When flashing to a board: set back to `1`.

Full plan: `docs/RENCANA_RAF_COM.md`.
Binding RTOS rules: `docs/RTOS_RULES.md`.
Items not yet hardware-tested: `docs/FASE1_KENDALA.md`.

---

## 6. `raf_hal` (Layer 1 — Hardware Abstraction Layer)

Isolates all ESP-IDF hardware APIs in `components/raf_hal/`. Headers in `components/raf_hal/include/` never include `driver/*`, `freertos/*`, `nimble/*`, `esp_https_ota.h`, or `esp_vfs_fat.h`.

| Header | Primary Functions |
|---|---|
| `raf_hal_gpio.h` | `raf_hal_gpio_config/write/read` + ISR dispatcher (`raf_hal_gpio_isr_init/attach/detach`) |
| `raf_hal_i2c.h` | Shared I2C master bus pool (`RAF_HAL_I2C_PORT_0/1` refcounted) + `raf_hal_i2c_dev_init/deinit/write/write_read` |
| `raf_hal_uart.h` | `raf_hal_uart_init/deinit/read/write/available` |
| `raf_hal_can.h` | ESP-IDF 6.0 TWAI (`esp_twai.h`), ISR RX queue (`raf_hal_can_init/deinit/receive/transmit/is_bus_ok`) |
| `raf_hal_storage.h` | Modular storage: `RAF_STORAGE_FLASH` (SPIFFS `/storage`), `RAF_STORAGE_SD_SPI` (FATFS `/sdcard`), `RAF_STORAGE_AUTO` |
| `raf_hal_ble.h` | NimBLE GATT Nordic UART Service (`raf_hal_ble_init/deinit/notify/is_connected/is_notify_enabled`) |
| `raf_hal_ota.h` | `raf_hal_ota_confirm_running_app`, `raf_hal_ota_perform`, `raf_hal_ota_get_running_partition` |
| `raf_hal_sys.h` | `raf_hal_time_us`, `raf_hal_delay_us/ms`, `raf_hal_free_heap_bytes`, `raf_hal_reboot` |

BLE Flash note: if `CONFIG_BT_ENABLED` is disabled in `sdkconfig`, `raf_hal_ble.c` compiles lightweight stubs returning `ESP_ERR_NOT_SUPPORTED`.

---

## 7. `raf_modules` (Layer 2 — Handle-Struct Device Drivers)

All drivers in `components/raf_modules/` follow the **handle struct** pattern and **must not** include `driver/*` or `raf_com.h`:

* `raf_mod_relay.h` (`raf_relay_t`): `raf_relay_configure/init/deinit/set/toggle/read/get_status/is_healthy`
* `raf_mod_imu.h` (`raf_imu_t`): `raf_imu_configure/init/deinit/read/get_last/is_healthy` (MPU6050 + 1D Kalman)
* `raf_mod_lcd.h` (`raf_lcd_t`): `raf_lcd_configure/init/deinit/load_custom_char/write_line/clear/is_healthy` (HD44780/PCF8574)

`raf_modules.h` uses `#if __has_include(...)` and defines `RAF_HAS_MOD_RELAY`, `RAF_HAS_MOD_IMU`, `RAF_HAS_MOD_LCD`, so removing a specific module does not cause compilation errors.

---

## 8. `raf_logger`, `raf_ble`, `raf_ota` (Layer 3 — Modular Services)

* **`raf_logger`** (`components/raf_logger/include/raf_logger.h`):
  * `raf_logger_init/start/stop/deinit`, `raf_logger_write(tag, line)` (non-blocking via `raf_rb_t`), `raf_logger_read_lines(max_lines, cb, ctx, &count)` (mutex-protected), `raf_logger_clear()`, `raf_logger_get_stats()`, `raf_logger_is_healthy()`.
  * Automatic rotation `<filename>` -> `<filename>.bak` upon reaching `max_file_bytes`.
* **`raf_ble`** (`components/raf_ble/include/raf_ble.h`):
  * `raf_ble_init/start/stop/deinit`, `raf_ble_set_rx_cb()`, `raf_ble_send(str)` (non-blocking via `raf_rb_t`), `raf_ble_is_connected()`, `raf_ble_is_healthy()`, `raf_ble_get_stats()`.
* **`raf_ota`** (`components/raf_ota/include/raf_ota.h`):
  * `raf_ota_init/deinit`, `raf_ota_start(url_override)` (non-blocking background task), `raf_ota_get_status()`, `raf_ota_state_name()`, `raf_ota_is_busy()`.
  * Automatic rollback confirmation in `raf_ota_init()` when `auto_confirm_on_boot = true`.

---

## 9. `raf_services` & Modern Boot Flow (`main/main.c` -> `main/user_app.c`)

`main/main.c` populates `raf_com_cfg_t` from `main/app_config.h` (which includes `main/bsp_board.h`) and calls `user_app_start(&s_com_cfg)` in `main/user_app.c`:

```c
raf_services_reset();

/* Uncomment (or comment //) desired services in main/user_app.c */
(void)raf_service_wired_enable(&com_cfg, on_link_rx_line, NULL);
(void)raf_service_wifi_mqtt_enable(&com_cfg);
(void)raf_service_logger_enable(&logger_cfg);
(void)raf_service_ble_enable(&ble_cfg, on_ble_rx_line, NULL);
(void)raf_service_ota_enable(&ota_cfg);

return raf_services_boot(s_user_modules,
                         sizeof(s_user_modules) / sizeof(s_user_modules[0]));
```

`raf_services_boot()` starts the selected opt-in services and then calls `raf_app_boot(&app_cfg)` (initializing `raf_com`, `raf_app_isr_init()`, `raf_init()`, registering `s_user_modules[]`, `raf_start()`, and `raf_com_start()`). The application state machine can be monitored/changed via `raf_app_set_state()` and `raf_app_get_state()` (`BOOT`, `NORMAL`, `ALARM`, `DEGRADED`).
