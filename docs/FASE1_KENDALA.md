# Phase 1 Limitations — Unverified Items

This document records **explicitly** what has already been proven and what
has not, so that when the board arrives we just execute the checklist — instead of trying to remember.

Last updated: 2026-12-14 (after Phase 3d health, MQTT broker/cred fix, 4MB flash, event prio 5).

---

## 1. Already Proven (Without Hardware)

| Item | Evidence |
|---|---|
| Configure + build ESP-IDF v6.0, target `esp32` | `idf.py build` succeeded, **0 warnings, 0 errors** |
| `raf_com.c` + `raf_com_event.c` compiled & linked | no undefined references |
| `raf_com_wifi.c` + `raf_com_netmgr.c` compiled & linked | build succeeded, 0 warnings |
| `raf_com_buffer.c` + `raf_com_cmd.c` compiled & linked | build succeeded, 0 warnings |
| `raf_com_mqtt.c` + `raf_com_mqtt.h` compiled & linked | build succeeded, 0 warnings |
| `raf_com_health.c` + `raf_com_health.h` compiled & linked | build succeeded, 0 warnings |
| 4MB flash + single app large partition | `CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y`, `CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE=y`; build: app 0xcc6c0 B, partition 0x177000 B (45% free) |
| Event bus dispatcher at prio 5 (above workers) | `raf_com_event.c` uses `RAF_PRIO_REALTIME`; log: `dispatcher active (prio=5)` |
| EMQX MQTT credentials (`emqx`/`public`) in config | `APP_MQTT_USER/PASS` populated; `mosquitto_sub` without credentials rejected by broker (`All subscription requests were denied`), connects OK with credentials |
| Buffer sink (mqtt) + cmd subscribe fn (mqtt) | sink = `raf_com_mqtt_publish_now`, subscribe fn = `raf_com_mqtt_subscribe` |
| Buffer + command selftest (`APP_ENABLE_COM_SELFTEST 1`) in QEMU | `RESULT: PASS`: overflow evicts oldest item, oversized payload rejected, flush calls sink 15/15, command handler called 1/1 |
| Binary size & remaining partition space | `idf.py size` (see Phase 2b/2c/3b/3c/3a reports) |
| Selftest paths (`APP_ENABLE_*_SELFTEST 1`) compiled | build succeeded, 0 warnings |
| Invalid config does not corrupt state | code: validation failed -> state remains `UNINITIALIZED` |
| State contract (publish before RUNNING -> `INVALID_STATE`) | code + init selftest |
| QEMU boot with `APP_ENABLE_WIFI 0` | `RAF_COM: start OK - state RUNNING (event bus)`, 0 errors, 0 resets |
| Separation of duties WiFi vs netmgr | `esp_wifi_connect()` only exists in `raf_com_netmgr.c` (verifiable via grep) |

## 2. NOT Yet Proven — Requires Board

| # | Item | How to Test |
|---|---|---|
| H1 | Real boot < 3 seconds, no panic | `idf.py -p COMx flash monitor` |
| H2 | `raf_com_init()` + `raf_com_start()` succeed on boot | check log `start OK — state RUNNING` |
| H3 | Event bus: 1000 events/sec without drops | set `APP_ENABLE_EVENT_SELFTEST 1`, check `RESULT: PASS` |
| H4 | Slow subscriber detection | same selftest, check `slow_callbacks >= 1` + warning log |
| H5 | WDT does not trigger while idle | leave running for 10 minutes, no reboot |
| H6 | Relay OFF on boot (GPIO 4) | measure pin / relay before firmware activates |
| H7 | LCD at address `0x27`/`0x3F` | I2C scan (Phase 4) |
| H8 | IMU at `0x68` | I2C scan (Phase 4) |
| H9 | UART GPIO 5 does not interfere with boot | boot 10x, does not enter download mode |
| H10 | `stack_high_water` of every task > 30% | `raf_print_stats()` after 10 minutes |
| H11 | `raf_com_stop()` then `raf_stop()` does not deadlock | call manually from console/test (Phase 5) |
| H12 | Heap does not drop over 24 hours | soak test (Phase 5) |
| H13 | WiFi obtains IP on real network | log `RAF_WIFI: got IP 192.168.x.x` < 15 seconds |
| H14 | Unplug router: `WIFI_DOWN` + correct backoff | log `NET_DOWN reason=...`, then `connect attempt #1..` with 2/4/8/16/32/60 s intervals |
| H15 | Replug router: automatic recovery | log `NET_UP`, `retry_count` returns to 0 |
| H16 | Wrong WiFi password: no reboot loop | `WIFI_DOWN reason=15` (4WAY_HANDSHAKE_TIMEOUT), backoff up to 60 s, device stays alive |
| H17 | netmgr stack is sufficient | `uxTaskGetStackHighWaterMark` / `raf_print_stats()` after 10 minutes |
| H18 | `esp_wifi_connect()` only called by netmgr | log review: no two retry sources, no connect spam |
| H19 | Buffer overflow evicts oldest item (does not block) | selftest 3b: `dropped_overflow >= 5`, queue stays at 15 entries |
| H20 | Oversized buffer payload is rejected | selftest 3b: push data > 191 B -> `ESP_ERR_INVALID_SIZE`, `rejected=1` |
| H21 | Buffer flush sends all items | selftest 3b: `sent=15`, `count=0`, sink called 15 times |
| H22 | Command enters queue and handler is invoked | selftest 3c: `hits=1`, `dispatched=1` |
| H23 | MQTT command re-subscription on reconnect | code: `subscribe_all()` called on `RAF_EV_MQTT_CONNECTED` |

## 3. Not Yet Testable Because Code Does Not Exist

| Item | Phase | Status |
|---|---|---|
| MQTT connect, LWT | 3 | code already exists (`raf_com_mqtt.c`), runtime not yet tested (requires hardware) |
| Command dispatcher (relay/reboot) | 3–4 | mechanism exists + selftest PASSED in QEMU; relay behavior not yet tested |
| HTTP `/status`, `/diag/events` | 6 | code does not exist yet |
| OTA + rollback | requires 2 MB vs 4 MB flash decision |

## 4. Pending / Decided Decisions

| Decision | Status | Impact |
|---|---|---|
| **4 MB** flash + single app large partition | **Decided (2026-12-14)** | 2-slot OTA still requires changing partitions (Phase 6), but flash size is now sufficient |
| **WROOM vs WROVER** | Still pending | WROVER: LCD 16/17 conflicts with PSRAM; `APP_BOARD_WROVER` already exists in `app_config.h` |
| Pull-down GPIO 4 / pull-up GPIO 5 / I2C pull-ups | Still pending | reliability & relay OFF on boot, before Phase 4 |
| MQTT broker: TLS or plain? | Dev: plain `mqtt://broker.emqx.io:1883` + credentials `emqx/public` | Production must move to a private broker + TLS + unique ACLs |
| Unique `APP_DEVICE_ID` per device | **Decided (dev):** `esp32-dev-01-a1b2` | Must be changed to a unique suffix before flashing another device to the public broker |

## 5. How to Run Selftests

```c
// main/app_config.h
#define APP_ENABLE_INIT_SELFTEST   1
#define APP_ENABLE_EVENT_SELFTEST  1
#define APP_ENABLE_COM_SELFTEST    1
```

Then:

```
idf.py build flash monitor
```

Expected output in the log:

```
[selftest] init(NULL)              -> ESP_ERR_INVALID_ARG
[selftest] init(empty cfg)         -> ESP_ERR_INVALID_ARG
[selftest] init(empty ssid)        -> ESP_ERR_INVALID_ARG
[selftest] init(keepalive 0)       -> ESP_ERR_INVALID_ARG
[selftest] publish before start    -> ESP_ERR_INVALID_STATE
[selftest] final state = 0 (expected 0 = UNINITIALIZED)
...
slow subscriber: 2xxx us (limit 100 us), event=HEALTH_WARN ...
[selftest] fast_cb=1000 (expected 1000) slow_cb=1 (expected 1)
[selftest] RESULT: PASS
```

**Do not forget to revert both flags back to `0` before release** — selftests add
boot time (~1.5 seconds) and trigger intentional warnings.

## 6. QEMU Notes

- QEMU (`qemu-xtensa` 9.2.2) is already installed on this machine; `idf.py qemu` works.
- **WiFi cannot run in QEMU.** When `esp_wifi_start()` executes,
  the emulator halts with:

  ```
  assert failed: esp_phy_enable phy_init.c:333
  (phy_module_has_clock_bits(PHY_INIT_MODEM_CLOCK_REQUIRED_BITS))
  ```

  That is a PHY emulation limitation, not a framework bug. For QEMU boot tests set
  `APP_ENABLE_WIFI 0` in `app_config.h`; the WiFi/netmgr path is skipped and boot
  is clean. **Set it back to `1` before flashing to a board.**
- On boot **with selftest**, a single line occasionally appeared:
  `task_wdt: esp_task_wdt_reset(707): task not found`. Root cause: the framework
  changed TWDT `idle_core_mask` to 0 during reconfiguration, and the idle task
  happened to call reset before unsubscription completed. Appears **once**, does not
  repeat, and **does not appear on final boot (selftest 0)**. Not a framework
  bug; if bothersome, set `CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0=n`.
- QEMU timing is not representative: an empty callback measured 157-296 us on
  the first event (cold start). Re-measure on hardware before concluding a
  B1 contract violation.

## 7. Gate Before Phase 4

Phase 4 (relay/IMU/LCD/UART) must not begin before the following
pass on hardware:

- [x] Boot -> `RAF_WIFI: got IP` < 10 seconds (user log 2026-12-14: ~5.6 s, RSSI -35)
- [x] Boot -> `RAF_NETMGR: NET_UP` < 15 seconds (user log 2026-12-14)
- [x] Boot -> `RAF_MQTT: connected (n=1)` < 20 seconds (user log 2026-12-14: ~9.1 s)
- [ ] Laptop subscribes to `device/<id>/#` and sees `online 1` (needs flashing firmware with `emqx/public` credentials; mosquitto needs `-u emqx -P public`)
- [ ] Publish at 1 Hz for 10 minutes from device -> laptop receives all with no drops
- [ ] Unplug router -> `MQTT_DISCONNECTED` -> buffer > 0 -> replug -> flush succeeds
- [ ] Command from laptop is dispatched (dummy handler OK)
- [ ] 1 hour without reboot/WDT

Runtime notes 2026-12-14 (user log): no flash size mismatch warning;
one `slow subscriber: 119 us` appeared once during cold-boot DHCP (lwIP preemption,
not a blocking callback). Verifying `mosquitto_sub` against `broker.emqx.io`
must use `-u emqx -P public` credentials; without them the broker denies the
subscribe request.
