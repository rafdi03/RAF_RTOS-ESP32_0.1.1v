# RTOS Rules — Mandatory for All Modules

This document is binding for `main/mod_*.c`, `components/raf_com`, and any module
added to the framework. It has one goal: the device must never hang, must never
run out of heap, and any issue must be observable from status/events rather than
scattered logs.

| # | Rule | Rationale |
|---|---|---|
| **R1** | No blocking calls in event handlers (`wifi_event`, `mqtt_event`) | Handlers run in an ESP-IDF task; blocking there stalls WiFi/MQTT completely |
| **R2** | Every module uses a **bounded** queue (`xQueueCreate(depth, size)`) | Unbounded queues cause OOM during data bursts |
| **R3** | Publishing events: from ISR use `xQueueSendFromISR`; from tasks use timeout 0 | Must never block; dropping an event is better than blocking the sender |
| **R4** | Single owner of connection state: **netmgr**. Other modules only read `raf_com_netmgr_get_status()` | Prevents race conditions and dual sources of truth |
| **R5** | Priorities: control/sensors `RAF_PRIO_MID`, networking `RAF_PRIO_LOW`. Event bus task (`raf_evt` dispatcher) uses `RAF_PRIO_REALTIME` so B1 callback measurements are accurate (netmgr/buffer use `RAF_PRIO_MID`). Never create a task with priority > 23 | ESP-IDF WiFi task runs at priority 23; higher-priority tasks can starve WiFi |
| **R6** | Stack: measure on hardware, keep **at least 30% headroom** (`stack_high_water` from `raf_task_get_stats`) | 2048 bytes suffices for simple tasks, not for JSON/`snprintf` |
| **R7** | Any task running its own loop must feed the WDT, or preferably register with `raf_core` (auto-feeds) | Tasks outside `raf_core` are unprotected and not fed |
| **R8** | Health task checks heap every 30 s; logs warning when `free_heap < APP_HEAP_MIN_WARN_BYTES` | Early detection of memory leaks |
| **R9** | ISRs must not perform I2C/SPI, MQTT, `malloc`, or `ESP_LOGI` | ISRs must be short; delegate all heavy work to a queue |
| **R10** | Never hold a mutex > 10 ms. Split long operations into two phases (copy data → release lock → process) | Holding locks too long blocks other tasks and increases jitter |
| **R11** | Validate config at init: invalid pin / empty credentials → log error + `ESP_ERR_INVALID_ARG` | Boot failures must be explicit, not mysterious |
| **R12** | `raf_com_init()` is idempotent-safe: a second call → `ESP_ERR_INVALID_STATE` | Well-behaved framework contract and prevents double init |

---

## Additional Rules for `raf_core`

1. **Do not** call `esp_task_wdt_init/reconfigure` or `esp_task_wdt_add` in other
   modules — the framework already owns the global TWDT.
2. Task callbacks **must not** wait for network events. If network data is needed,
   read a status snapshot (non-blocking) or queue it via a queue.
3. `raf_com_publish()` (Phase 3) is designed to be **non-blocking**: when offline, data enters
   the buffer and the function immediately returns `ESP_OK`.
4. When changing period at runtime, use `raf_task_set_period()`; do not modify
   the config struct directly.
5. `raf_stop()` must not be called from inside a framework task callback.

---

## Event Bus Rules (`raf_com_event`, B1 Design)

One queue, one dispatcher task, subscribers called **sequentially**.
The consequences are binding:

| # | Rule | Rationale |
|---|---|---|
| **E1** | Subscriber callbacks **must not block** (`vTaskDelay`, `xQueueReceive` timeout > 0, blocking I2C/SPI/UART/MQTT) | One slow callback delays every other subscriber |
| **E2** | Target callback duration **< 100 µs** (`RAF_COM_EVENT_SLOW_CB_US`). Framework measures; violations increment `slow_callbacks` and are logged | Early bus bottleneck detection |
| **E3** | Callbacks may only: set a flag, `xEventGroupSetBits`, `xQueueSend` with timeout 0 to a module queue, or increment a counter | Upholds E1/E2 |
| **E4** | Heavy work (JSON, parsing, MQTT, LCD) runs in a module task, never in the callback | Work delegation |
| **E5** | `raf_com_event_publish()` is only valid while the bus is RUNNING; queue full → drop event, **sender is never blocked** | R1/R3 |
| **E6** | `raf_com_event_subscribe()` only before `raf_com_start()` (table is read-only while running) | Lock-free dispatch path |
| **E7** | `esp_event` handlers (WiFi/MQTT) only **publish** events, never run business logic | R1: handlers run in an IDF task |

Correct pattern:

```
esp_wifi WIFI_EVENT_STA_DISCONNECTED
  -> wifi_event_handler            [IDF task, publish only]
    -> raf_com_event_publish(WIFI_DOWN, reason)   [non-blocking]
      -> event task
        -> subscriber netmgr: xEventGroupSetBits() [< 100 us]
```

Incorrect pattern (do not do this):

```
esp_wifi WIFI_EVENT_STA_DISCONNECTED
  -> wifi_event_handler
    -> netmgr_process_disconnect()   [blocking -> WiFi completely stalls]
```

---

## Source File Rules

Not RTOS rules, but proven to break builds:

| # | Rule | Real-world failure |
|---|---|---|
| **S1** | All `.c/.h` files must be **pure ASCII**. Never use `—`, `★`, `Ω`, `µ`, `→` | `idf.py` crashes with `UnicodeEncodeError: 'charmap'` on cp1252 console when printing compiler error lines |
| **S2** | Never run "convert to uppercase" on source files | `#define` becomes `#DEFINE`, `0x27` becomes `0X27`, `2.5f` becomes `2.5F` — all invalid |
| **S3** | Comments may be in Indonesian, but without Unicode characters | Same as S1 |
| **S4** | Adding a `.c` file under `raf_com/src/` requires adding its line to `CMakeLists.txt` | Explicit `SRCS`; forgetting it causes `undefined reference` |

---

## Hardware Rules (from Phase 0)

| Item | Mandatory |
|---|---|
| Relay GPIO 4 | 10 kΩ pull-down to GND — relay must be OFF at boot |
| Relay module | Use an optocoupler, not a coil driven directly by GPIO |
| UART RX GPIO 5 | 10 kΩ pull-up (strapping pin) |
| I2C SDA/SCL (16/17 and 14/27) | 4.7 kΩ pull-ups to 3V3 |
| LCD | Default address `0x27`; if blank try `0x3F` |
| IMU | MPU6050 default `0x68` |
| WROVER board | PSRAM uses GPIO 16/17 — LCD must move pins (e.g., 21/22) |

---

## Pre-"Stable" Claim Checklist

- [ ] Boot < 3 seconds, all `required` modules register without error
- [ ] Unplug router → `WIFI_DOWN` event, buffer fills, reconnect < 30 seconds
- [ ] Broker down for 5 minutes → all data flushes once broker recovers
- [ ] 100 consecutive commands → all dispatched, no crash
- [ ] Power cut while relay ON → boots with relay OFF
- [ ] 24-hour soak → `free_heap` > 30 KB, no WDT triggers
- [ ] `stack_high_water` of every task > 30% of `stack_size`
- [ ] `raf_stop()` → `raf_init()` → `raf_start()` succeeds with no leaks
