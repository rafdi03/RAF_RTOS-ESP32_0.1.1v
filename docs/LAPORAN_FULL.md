# Full Report - RAF Framework (All Steps Performed)

Date: 2026-12-14 (runtime update)
Final status: Phase 1 completed, Phase 2a (event bus), 2b (WiFi), 2c (netmgr),
Phase 3b (offline buffer), 3c (command dispatcher), 3a (MQTT transport), 3d (health)
completed, green build, and initial hardware boot verified (WiFi+NET_UP+MQTT connected).
Phase 4 (hardware modules), Phase 5 (soak), and Phase 6 (HTTP/OTA) are still pending.

---

## 1. Guiding Principles Across All Steps

- Single configuration file: `main/app_config.h`. The framework (`components/raf_*`)
  must not include this file.
- Pure ASCII `.c`/`.h` files (no em dashes, stars, omega, mu, or arrows).
  Preprocessor directives must be lowercase (`#define`, `#if`).
- Explicit `SRCS` in CMake per component (no `SRC_DIRS` globbing).
- Binding RTOS rules: no blocking in event handlers, bounded queues,
  non-blocking publish, netmgr as the sole caller of `esp_wifi_connect()`,
  no task priority > 23, stack >= 30% headroom, heap health check,
  and no mutex held for too long.
- Event bus (B1): single queue + single consumer, subscriber callbacks must take
  < 100 us, and may only set flags / `xQueueSend` with timeout 0 / increment counters.
- Publish/subscribe/command push return `ESP_ERR_INVALID_STATE`
  unless the state is `RUNNING`.
- `raf_com_stop()` is independent from `raf_stop()`; `STOPPED` is terminal in v1.0.

## 2. Phase 0 - Backup

- Initial backup stored at `backup/Project_ESP_v0.9_stable.zip`.
- Legacy `raf_com` code moved to `legacy/raf_com_legacy/` and is no longer
  built (kept for reference only).

## 3. Phase 1 - Single Config, raf_com Lifecycle, State Contract

Main files:

- `main/app_config.h` - single configuration file (credentials, topics, pins,
  build flags).
- `components/raf_com/src/raf_com.c` - init (validate config, store config,
  initialize event bus), start (start event bus, WiFi, netmgr,
  buffer, cmd), stop (sequential), status snapshot, `raf_com_get_state()`,
  `raf_com_get_config()` (const pointer), and `raf_com_get_config_copy()`.
- `components/raf_com/include/raf_com_types.h` - state contract
  (`UNINITIALIZED -> INITIALIZED -> RUNNING -> STOPPED`, `STOPPED` is terminal),
  event enum, `raf_com_cfg_t`.
- `components/raf_com/include/raf_com_event.h` - event bus (queue 64,
  recent 256, max subscribers 16), subscribe only before start.

Key fixes from review:

- State integrity: invalid config does not change state
  (remains `UNINITIALIZED`, can be retried).
- `raf_com_get_config()` returns const, `raf_com_get_config_copy()` for a copy.
- Mutex is not destroyed in `raf_com_stop()`.
- `main/app_config.h` rewritten: proper casing, ASCII, credentials intact.
- 16 `.c`/`.h` files cleaned to pure ASCII (verified: 0 non-ASCII characters).
- `MINIMAL_BUILD` warning removed.
- Git submodule noise fixed via `GIT_EXECUTABLE` in root `CMakeLists.txt`
  and `build.ps1`.
- Initial tags: `v1.0-fase1`, `v1.0-fase1.1`.

## 4. Phase 2a - Event Bus

Files: `components/raf_com/src/raf_com_event.c`,
`components/raf_com/include/raf_com_event.h`.

Contents:

- 64-entry queue, 256-entry recent ring, max 16 subscribers.
- Non-blocking publish from tasks/ISRs (ISR for wifi/netmgr handlers);
  only publishes when the bus is `RUNNING`.
- Subscriber callback signature: `void (*)(const raf_com_event_msg_t *, void *)`
  (adjusted from the original plan, not `(uint32_t, uint32_t, void*)`).
- Slow callback detection: 100 us threshold.
- Statistics (`published`, `dropped`, `dispatched`, `slow_callbacks`, `queue_high_water`)
  and recent event dump.
- Selftest `APP_ENABLE_EVENT_SELFTEST 1`: 1000 events/sec with zero drops,
  `fast_cb=1000`, `slow_cb=1`, RESULT: PASS in QEMU.

## 5. Phase 2b - WiFi STA (raf_com_wifi)

Files: `components/raf_com/src/raf_com_wifi.c`,
`components/raf_com/include/raf_com_wifi.h`.

Contents:

- NVS (`nvs_flash_init` with erase + retry if partition is corrupted),
  `esp_netif`, default event loop, `esp_netif_create_default_wifi_sta`,
  `esp_wifi_init`, STA config (SSID/password validated for 32/64 bytes),
  `WIFI_STORAGE_RAM` so reconnects do not write to NVS.
- Event handler only **publishes**: `WIFI_STARTED`, `WIFI_UP` (`GOT_IP`),
  `WIFI_DOWN` (reason). **Not a single `esp_wifi_connect()` call in this file**
  (verified via grep; the sole caller is in `raf_com_netmgr.c`).
- Status: `connected`, `rssi`, connect/disconnect counts, `last_disconnect_reason`.
- `APP_ENABLE_WIFI` (1 = enabled, 0 = QEMU/no RF, driver not initialized),
  `APP_BOARD_WROVER` for PSRAM pins (LCD moves to 21/22).

## 6. Phase 2c - netmgr (raf_com_netmgr)

Files: `components/raf_com/src/raf_com_netmgr.c`,
`components/raf_com/include/raf_com_netmgr.h`.

Contents:

- Subscriber only calls `xEventGroupSetBits()` (well below 100 us, B1/E3).
- State machine: `IDLE -> CONNECTING -> ONLINE / BACKOFF`.
- Backoff: 2, 4, 8, 16, 32, 60, 60, ... seconds (derived from
  `APP_WIFI_RETRY_DELAY_MS`); `retry_max` only triggers a single warning,
  the device KEEPS retrying every 60 s (to recover after prolonged outages).
- First connection belongs to netmgr; connect timeout 15 s.
- Publishes `NET_UP`/`NET_DOWN` from the task (not from the event callback).
- `raf_com_netmgr_is_online()`, `raf_com_netmgr_get_status()`.
- netmgr subscription is registered in `raf_com_init()` (must happen before the event bus
  starts running).

Intentional design decisions (from plan):

1. Subscriber signature uses the existing one
   (`void (*)(const raf_com_event_msg_t *, void *)`).
2. Subscribe in init, create task in start.
3. New event `RAF_EV_WIFI_STARTED` so the WiFi handler does not call
   `esp_wifi_connect()`.
4. `retry_max` is not a hard stop.

## 7. Phase 3b - Offline Buffer

Files: `components/raf_com/src/raf_com_buffer.c`,
`components/raf_com/include/raf_com_buffer.h`.

Contents:

- Fixed-entry queue (264 B/entry), capacity = `buffer_bytes / 264`
  (from config 4096 B -> 15 entries).
- `raf_com_buffer_push()` is non-blocking: oversized items are rejected
  (`ESP_ERR_INVALID_SIZE`, `rejected++`, `BUFFER_FULL` event code 2);
  full queue -> oldest item is evicted (`dropped_overflow++`, code 1).
- TTL: expired items are dropped during flush (`dropped_ttl++`, code 3).
- Task `raf_buf` (prio 3, stack 3072, polling 500 ms) calls the transport
  sink; if sink fails -> item is retained and retried later.
- Sink is registered via `raf_com_buffer_set_sink()`; buffer has no knowledge of MQTT.

## 8. Phase 3c - Command Dispatcher

Files: `components/raf_com/src/raf_com_cmd.c`,
`components/raf_com/include/raf_com_cmd.h`.

Contents:

- Handler table (max 8, exact match per topic), `raf_com_cmd_register()`
  only allowed before start.
- Command queue (depth from config `cmd_queue_depth`, capped at 32), non-blocking
  push from MQTT handler; full queue -> command is dropped
  (`dropped_full++`).
- Task `raf_cmd` (prio 4, stack 4096) executes handlers; publishes
  `RAF_EV_CMD_RECEIVED` after calling the handler.
- Command topic subscription is re-applied on `RAF_EV_MQTT_CONNECTED`
  (`subscribe_all()`), using the transport-provided function
  (`raf_com_cmd_set_subscribe_fn()` - for 3a).
- Statistics: `received`, `dispatched`, `no_handler`, `dropped_full`, `rejected`.

## 9. Event Bus Fix: Per-Callback Timing Measurement

Before: duration was measured from before to after the entire loop, so
an event with no subscribers could be reported as "slow" (observed 196-274 us in
QEMU).

After: each callback is measured individually (`esp_timer_get_time` before/after
`cb`); only events with valid subscribers increment
`slow_callbacks`; the `slot=N` column identifies the slowest slot.

## 10. Verification

### Build

- `idf.py build` -> **0 warnings, 0 errors** (all phases, including production).
- `.c`/`.h` files: **0 non-ASCII characters**.
- `esp_wifi_connect()` only appears in `raf_com_netmgr.c` (sole caller).

Binary / partition size:

| Stage | bin | DRAM | IRAM | Flash code | Flash data |
|---|---|---|---|---|---|
| Phase 1 | 0x258E0 (153,824 B) | 23,404 B (12.95%) | 46,191 B (35.24%) | 57,206 B | 39,528 B |
| Phase 2b/2c (WiFi) | 0xBCE00 (773,632 B) | 45,463 B (25.15%) | 89,911 B (68.6%) | 554,010 B | 111,824 B |
| Phase 3b/3c (final) | 0xBDDF0 (777,712 B) | 46,167 B (25.54%) | 89,911 B (68.6%) | 557,126 B | 112,768 B |

Remaining application partition: 26% (`0x42210` B out of 1 MB). The jump from 154 KB to
774 KB comes from `wpa_supplicant` + `mbedtls` actually being linked.

### QEMU

- QEMU (qemu-xtensa 9.2.2) is installed on this machine; `idf.py qemu` works.
- **WiFi cannot run in QEMU**: `esp_wifi_start()` halts the
  emulator with `assert failed: esp_phy_enable (phy_module_has_clock_bits)`.
  That is a PHY emulation limitation, not a code bug.
- With `APP_ENABLE_WIFI 0`: clean boot, 0 errors, 0 resets.
  `RAF_COM: start OK - state RUNNING (event bus)` (after log adjustment:
  `start OK - state RUNNING (event bus + buffer + cmd)` when running
  without WiFi).
- Booting with `APP_ENABLE_WIFI 1` in QEMU is invalid for RF verification.

### Selftests Passed in QEMU

Event bus (`APP_ENABLE_EVENT_SELFTEST 1`):

```
[ selftest] published=1008 dropped=0 dispatched=1008
[ selftest] fast_cb=1000 (expected 1000) slow_cb=1 (expected 1)
[ selftest] RESULT: PASS
```

Buffer + command (`APP_ENABLE_COM_SELFTEST 1`):

```
[com-selftest] overflow: dropped=5 count=15/15
[com-selftest] large payload -> ESP_ERR_INVALID_SIZE (rejected=1)
[com-selftest] flush: sent=15 count=0 sink=15
[com-selftest] cmd: push=ESP_OK hits=1 dispatched=1
[com-selftest] RESULT: PASS
```

Production flags reverted to `0` for all `*_SELFTEST` and
`APP_ENABLE_WIFI 1`.

## 11. Files Created / Modified (raf_com)

New:

- `components/raf_com/include/raf_com_wifi.h`, `raf_com_netmgr.h`,
  `raf_com_buffer.h`, `raf_com_cmd.h`
- `components/raf_com/src/raf_com_wifi.c`, `raf_com_netmgr.c`,
  `raf_com_buffer.c`, `raf_com_cmd.c`

Modified:

- `raf_com.c` (lifecycle wiring for buffer + cmd, cleanup chain, status
  `buffer_count`, adaptive logging)
- `raf_com_types.h` (event `RAF_EV_WIFI_STARTED`, `wifi.enabled`,
  `buffer` field in config)
- `raf_com.h` (include new headers)
- `components/raf_com/CMakeLists.txt` (explicit `SRCS` + `esp_netif`)
- `main/app_config.h` (`APP_ENABLE_WIFI`, `APP_ENABLE_COM_SELFTEST`,
  `BUFFER_SIZE_BYTES`, `BUFFER_TTL_MS`, `CMD_QUEUE_DEPTH`)
- `main/main.c` (config bridge, early command handler registration,
  buffer+cmd selftest task at end)
- `components/raf_com/src/raf_com_event.c` (per-callback timing)

## 12. Documentation

- `docs/LAPORAN_PERBAIKAN.md` - Part V (2b/2c) and Part VI (3b/3c).
- `docs/STRUKTUR.md` - module map, `raf_com` contents, file responsibilities,
  boot flow.
- `docs/FASE1_KENDALA.md` - non-hardware evidence + checklist H13-H23.
- `docs/RENCANA_RAF_COM.md` - updated status.
- `README.md` - component status.
- `docs/RTOS_RULES.md` - rules R1-R12, E1-E7, S1-S4 (already exists).

## 13. Git

Commits:

- `b65a909` - v1.0 fase 1+2a: config tunggal, raf_com lifecycle, event bus B1
- `fc16969` - docs: catatan QEMU + kendala TWDT idle
- `01df788` - fix(build): app_config case, ASCII source, MINIMAL_BUILD, git submodule noise + build.ps1
- `b5f7a8c` - feat(com): fase 2b WiFi STA + 2c netmgr (event-only handler, backoff 2-60s)
- `a6774cc` - feat(com): fase 3b offline buffer + 3c command dispatcher; perbaiki pengukuran timing event bus per callback

Tags:

- `v1.0-fase1`
- `v1.0-fase1.1`
- `v1.0-fase2c`
- `v1.0-fase3bc`

## 14. Unproven Items (Requires Board)

Checklist in `docs/FASE1_KENDALA.md` (H1-H12 basic hardware, H13-H18 WiFi/netmgr,
H19-H23 buffer/cmd mechanics, plus MQTT/LWT, relay commands, health, Phase 4 modules,
soak, OTA).

Special notes:

- The WiFi/netmgr path cannot be tested in QEMU yet (not a code bug).
- B1 callback timings from QEMU are not representative (cold start 157-296 us);
  need measurement on actual hardware.
- Public EMQX MQTT broker (`broker.emqx.io:1883`) requires default
  credentials `emqx` / `public` for client subscriptions (without credentials
  `mosquitto_sub` receives "All subscription requests were denied"). Firmware
  config has already been populated with these credentials.
- Flash decided as **4MB** + partition table `Single factory app (large)`.
  2-slot OTA is still awaiting Phase 6 (requires partition layout change).
- Open decisions still pending: WROOM vs WROVER (before Phase 4 LCD),
  pull-down/up on critical pins, TLS/private broker for production.

## 15. Next Steps

1. **End-to-end MQTT verification (after flashing new firmware)**:
   subscribe to `device/esp32-dev-01-a1b2/#` with `-u emqx -P public` and
   verify retained LWT `online 1` and incoming JSON health payload.
2. **Hardware gate G6-G8**: unplug/replug router (backoff + `NET_UP` again),
   real buffer overflow/flush, 1-hour soak without reboot/WDT.
3. **Phase 4**: relay (GPIO 4), IMU (I2C 0x68), LCD (recommended HD44780/PCF8574
   mini-driver, pins 17/16 for WROOM or 22/21 for WROVER), UART.
4. **Phase 5**: 24-hour soak (stable heap, stack watermark >30%).
5. **Phase 6**: HTTP diagnostic and OTA (switch partition table to 2-slot OTA
   layout; 4MB flash is already ready).

---

Detailed phase-by-phase reports are in `docs/LAPORAN_PERBAIKAN.md` (Part V and
Part VI).
