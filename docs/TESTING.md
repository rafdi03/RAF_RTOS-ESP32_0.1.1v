# Module Testing Guide (TESTING)

This document explains how to test application modules both **without hardware** (QEMU emulator / mocks) and **with ESP32 hardware**.

---

## 1. Testing Without Hardware (QEMU + Self-Test)

QEMU (`qemu-xtensa`) can verify the boot sequence, scheduler, event bus, offline buffer, and command dispatcher without a physical board.

1. **Disable WiFi in `main/app_config.h`** (QEMU does not emulate an RF PHY):
   ```c
   #define APP_ENABLE_WIFI 0
   ```
2. **Temporarily enable self-test flags**:
   ```c
   #define APP_ENABLE_INIT_SELFTEST   1
   #define APP_ENABLE_EVENT_SELFTEST  1
   #define APP_ENABLE_COM_SELFTEST    1
   ```
3. **Build and run in QEMU**:
   ```powershell
   .\build.ps1 build
   .\build.ps1 qemu monitor
   ```
   Verify that the log prints `[selftest] HASIL: LULUS` for the event bus and buffer/command tests.
4. **Restore `APP_ENABLE_WIFI` to `1` and all `*_SELFTEST` flags to `0`** before flashing to hardware.

---

## 2. Unit-Test / Mock Pattern for User Modules

Follow the template pattern in `examples/test_skeleton.c`:

- **Injection Point**: separate sensor reading functions (I2C/SPI/ADC) from processing/publishing logic using function pointers or `#ifdef RAF_TEST_ENV`, so threshold logic, Kalman filters, and JSON formatting can be tested with synthetic data arrays.
- **Simulation Hook**: provide test helper functions (e.g., calling `mod_relay_set(true, "test")` or `raf_com_cmd_queue_push(...)`) to exercise module reaction paths without waiting for an MQTT broker or physical button.

---

## 3. Memory & Stack Verification

Every new module must pass the following memory checks on hardware:

1. **Stack Headroom**: run for at least 10 minutes, then check `raf_print_stats()` output or call `raf_task_get_stats(id, &st)`:
   - Ensure `st.stack_high_water` (minimum remaining stack in bytes) is **>= 30%** of `stack_size`.
2. **Heap Leaks**: compare `esp_get_free_heap_size()` and `esp_get_minimum_free_heap_size()` at minute 1 and minute 10 (or via the `device/<id>/health` topic payload). A stable heap indicates no memory leaks.

---

## 4. Minimum Test Matrix Before Module Release

| # | Scenario | Pass Criteria |
|---|---|---|
| 1 | Boot without sensor/LCD (`required = false`) | System stays `RUNNING`, other modules active, no panic |
| 2 | WiFi + MQTT connected | `NET_UP` < 15s, `MQTT_CONNECTED` < 20s, data appears on broker |
| 3 | Disconnect router for 2 minutes, then reconnect | Buffer holds offline data, flushes automatically on reconnect |
| 4 | Send MQTT commands (`relay/cmd`, `cmd/reboot`) | Executed by `raf_cmd` task, relay & LCD states stay synchronized |
| 5 | Run continuously for 1 hour | `Overrun == 0`, `MissPer == 0`, no WDT reset, `min_heap > 30 KB` |
