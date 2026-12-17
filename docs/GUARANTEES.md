# Guarantees & Deterministic Contracts (GUARANTEES)

This document defines **what is guaranteed** and **what is not guaranteed** by RAF Framework v1.0, along with contract numbers for scheduler and communication metrics.

---

## 1. Task Execution Budgets (`raf_core`)

FreeRTOS runs at `CONFIG_FREERTOS_HZ = 100` (**1 tick = 10 ms**).

| Priority | Value | Usage | Callback Duration Budget |
|---|---|---|---|
| `RAF_PRIO_REALTIME` | 5 | Internal dispatcher (`raf_evt`) / time-critical | `< 100 us` (must be brief) |
| `RAF_PRIO_HIGH` | 4 | Actuator control (e.g., `relay`), safety | `< 2 ms` |
| `RAF_PRIO_MID` | 3 | Sensor polling (`imu`, `uart`), `netmgr`, `raf_buf`, `raf_cmd` | `< 5 ms` (if exceeded, application bug) |
| `RAF_PRIO_LOW` | 2 | Display (`lcd`), `raf_health`, `monitor` | `< 20 ms` (always `< deadline_ms`) |
| `RAF_PRIO_BACKGROUND` | 1 | Non-critical / background work | `< 50 ms` |

### When to Be Suspicious of `raf_print_stats()` Metrics

- **`Overrun > 0`**: callback duration exceeded `deadline_ms`. Check for blocking I/O or delays inside the callback.
- **`MissPer > 0`**: task woke up >= 1 full period late. Usually caused by a higher-priority task hogging CPU or `period_ms` being too tight (10-20 ms) for a heavy workload.
- **`Jitter` (`max_jitter_us`)**: at `CONFIG_FREERTOS_HZ = 100`, normal jitter from tick granularity and WiFi/lwIP preemption is `<= 10000 us` (10 ms). If > `period_ms / 2`, re-evaluate priority or core affinity.
- **`stack_high_water`**: minimum remaining stack **must be >= 30%** of the allocated `stack_size`.

---

## 2. Event Bus Latency Budget (`raf_com_event`)

**B1** design (1 queue, 1 `raf_evt` task at prio 5, subscribers called sequentially):

- **Publish -> dispatch latency**: `< 100 us` (measured on hardware after cold boot), as long as the queue (`RAF_COM_EVENT_QUEUE_DEPTH = 64`) is not full.
- **Subscriber callback budget**: `< 100 us` (`RAF_COM_EVENT_SLOW_CB_US`). Violations are recorded in `stats.slow_callbacks` and logged.
- **Cold-boot exception**: 1 `slow subscriber (~119 us)` warning may appear once during the DHCP window due to system/lwIP task preemption. This is not a B1 violation.

---

## 3. Boot Time Budgets

| Scenario | Target to `RUNNING` State |
|---|---|
| Without WiFi (`APP_ENABLE_WIFI 0`) | `< 2 seconds` |
| Normal WiFi (STA 2.4 GHz) | `< 10 seconds` (`NET_UP` ~5-6 s, `MQTT_CONNECTED` ~9-10 s) |

---

## 4. Worst-Case Guarantees

| Subsystem | Worst-Case Guarantee |
|---|---|
| `raf_com_publish()` | **Never blocks.** If MQTT is offline, enters the offline buffer. If the buffer is full, the oldest item is dropped (FIFO) and `RAF_EV_BUFFER_FULL` is emitted. |
| `raf_com_event_publish()` | **Never blocks** (timeout 0). If the queue is full (64 items), the event is dropped and `queue_dropped` is incremented. |
| `raf_com_cmd` | **Never blocks the MQTT task.** If `cmd_queue_depth` (default 8) is full, new commands are dropped and `dropped_full` is incremented. |
| `raf_com_netmgr` | **Continuous reconnect.** Exponential backoff `retry_delay_ms` x2 up to a maximum of `60000 ms` (60 s). Never enters a reboot loop due to a wrong password or offline router. |
| Watchdog (`TWDT`) | Minimum timeout `12000 ms`, automatically expanded to `max_period + 3000 ms`. A task stuck > timeout triggers panic + reboot (`RAF_CONFIG_WDT_TRIGGER_PANIC = 1`). |

---

## 5. What the Framework Does NOT Guarantee

1. **Persistence across reboots**: the offline buffer lives in RAM, not flash/NVS. Buffered data is lost if the device reboots or loses power.
2. **Delivery guarantee for QoS 0 / commands under load**: MQTT commands arriving while `cmd_queue` is full are dropped.
3. **Sub-millisecond hard real-time**: with a 10 ms FreeRTOS tick and an active WiFi/lwIP stack, this framework is *soft real-time* for IoT/industrial applications, not a replacement for sub-ms interrupts/DMA.
4. **Cross-task crash isolation**: if a module triggers a *null pointer dereference* or *stack overflow*, the entire ESP32 will panic/reboot.
