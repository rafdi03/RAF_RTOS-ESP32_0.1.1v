# Failure Modes & Recoverability

This document explains failure classification, error code semantics, and system behavior during field faults.

---

## 1. Error Classification (Failure Semantics)

Every error in RAF Framework falls into one of 3 categories:

| Category | Meaning | System Impact | Expected Action |
|---|---|---|---|
| **Recoverable** | Temporary disturbance that can recover automatically | Operation deferred, retries run | No user intervention needed; monitor status/logs |
| **Degraded** | System continues operating with reduced capacity | Some data/features dropped or skipped | Check buffer capacity, connectivity, or optional modules |
| **Fatal** | Unsafe condition or exhausted resources | Boot aborted (`ESP_ERROR_CHECK`) or WDT reboot | Fix config/hardware/stack and reset |

---

## 2. Error Catalog & Core API Contracts

### `raf_com_publish(topic, data, qos)`
- `ESP_OK`: successfully sent to MQTT, or queued in the offline buffer when MQTT is offline.
- `ESP_ERR_INVALID_ARG`: `topic` or `data` is NULL.
- `ESP_ERR_INVALID_STATE`: `raf_com` is not yet `RUNNING`.
- `ESP_ERR_INVALID_SIZE`: `topic >= 64` or `data >= 192` bytes (rejected, never silently truncated).
- `ESP_ERR_NO_MEM`: buffer is full and the item failed to enqueue even after eviction.

### `raf_task_register(config, out_id)`
- `ESP_OK`: task registered.
- `ESP_ERR_INVALID_ARG`: `callback == NULL`, empty name, `period_ms < 1 tick` (< 10 ms), `deadline_ms > period_ms`, `priority` outside `1..5`, `stack_size` outside `0` or `< 2048`.
- `ESP_ERR_INVALID_STATE`: called before `raf_init()` or after `raf_start()`.
- `ESP_ERR_NO_MEM`: slots full (`RAF_CONFIG_MAX_TASKS`) or mutex allocation failed.

### `raf_com_init(cfg)`
- `ESP_OK`: config valid, state transitions to `INITIALIZED`.
- `ESP_ERR_INVALID_ARG`: invalid config (`device_id`, `wifi.ssid`, `mqtt.uri`, or `health.topic` empty; `keepalive_s <= 0`; `buffer_bytes == 0`). **State remains `UNINITIALIZED`** so the caller can fix the config and retry.
- `ESP_ERR_INVALID_STATE`: already initialized.

---

## 3. Failure Mode & Recovery Matrix (Troubleshooting)

| Failure Condition | Category | What Happens in the System | What the User Should Do |
|---|---|---|---|
| **WiFi down / router unplugged for 10 minutes** | Recoverable | `raf_com_wifi` publishes `RAF_EV_WIFI_DOWN`. `netmgr` enters `BACKOFF` (2s, 4s, 8s... max 60s). Application publishes enter the offline buffer. When the router comes back online, `netmgr` reconnects automatically and flushes the buffer. | No action needed; ensure `BUFFER_SIZE_BYTES` and `BUFFER_TTL_MS` are sufficient for the expected offline window. |
| **Wrong WiFi password** | Recoverable | `WIFI_DOWN reason=15` (`4WAY_HANDSHAKE_TIMEOUT`). Backoff grows up to 60 s. Device **does not** reboot-loop. | Fix `APP_WIFI_SSID` / `APP_WIFI_PASSWORD` in `main/app_config.h` and re-flash. |
| **MQTT broker down for 1 hour** | Degraded | `RAF_EV_MQTT_DISCONNECTED`. Publishes enter the offline buffer. If capacity is reached, the **oldest** item is dropped (FIFO) and `RAF_EV_BUFFER_FULL` is emitted. Items older than `BUFFER_TTL_MS` (default 10 minutes) are discarded on flush. | Intentional design choice (bounded RAM). Increase `BUFFER_SIZE_BYTES` / `BUFFER_TTL_MS` if longer retention is needed, or inspect the broker. |
| **Payload > 191 bytes to `raf_com_publish`** | Degraded | While offline, `raf_com_buffer_push` rejects with `ESP_ERR_INVALID_SIZE` and increments the `rejected` counter. | Keep JSON payloads under 192 bytes or increase `RAF_COM_BUF_DATA_MAX`. |
| **I2C sensor / LCD disconnected** | Degraded | Modules `imu` and `lcd` are set to `.required = false`. If I2C probing fails at boot, the module is skipped with a warning; `relay`, `uart`, `wifi`, `mqtt`, and `health` keep running normally. | Check SDA/SCL wiring and 4.7k ohm pull-ups to 3V3, then reset the board. |
| **User task hung / long blocking call** | Fatal | Task fails to reset TWDT within `timeout_ms` (`15000 ms` / `max_period + 3000 ms`). With `RAF_CONFIG_WDT_TRIGGER_PANIC = 1`, ESP32 panics and automatically reboots. | Never disable `RAF_CONFIG_WDT_TRIGGER_PANIC` in production. Break up long operations or move them to a non-blocking state machine. |
| **Stack overflow / heap exhaustion** | Fatal | ESP32 panics (`Stack canary watchpoint` / `LoadProhibited`) and reboots. Early warning is logged by `RAF_HEALTH` when `free_heap < APP_HEAP_MIN_WARN_BYTES` (30 KB). | Inspect `stack_high_water` in `raf_print_stats()`, and increase the affected module's `stack_size` so remaining stack >= 30%. |
| **Power loss during NVS write (v1.1+)** | Recoverable | ESP-IDF NVS is atomic per entry; if an entry is corrupted/incomplete, reads fall back to compile-time defaults in `app_config.h`. | Use `raf_config_reset()` if all setpoints need to be restored to defaults. |
