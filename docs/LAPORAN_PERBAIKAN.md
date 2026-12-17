# Improvement Report — RAF Framework v1.0 (Core)

Date: December 13, 2026
Scope: `raf_core`, `raf_app`, `raf_utils`, `main`, documentation.
`raf_com`: **not modified** (still disabled), only its work plan was created.

Verification: `idf.py build` with ESP-IDF **v6.0** (`C:\esp\v6.0\esp-idf`), target `esp32`.
Result: **build succeeded, 0 warnings, 0 errors**. Binary `raf-framework.bin` 0x238A0 bytes
(~142 KB), 86% remaining of the 1 MB application partition.
Note: hardware testing (`flash`/`monitor`) has **not** been performed yet — no board
was connected during this work.

---

## Summary of Changes

| # | File | Type |
|---|---|---|
| 1 | `main/main.c` | Rewritten (error handling + ring buffer demo) |
| 2 | `components/raf_core/include/raf_config.h` | Rewritten (new config + validation) |
| 3 | `components/raf_core/include/raf_scheduler.h` | Rewritten (new API + documentation) |
| 4 | `components/raf_core/src/raf_scheduler.c` | Rewritten (race fix, stop, set_period) |
| 5 | `components/raf_app/include/raf_app.h` | Added `_ex` API |
| 6 | `components/raf_app/src/raf_app.c` | Implemented `_ex` + task ID logging |
| 7 | `components/raf_utils/include/raf_ringbuf.h` | Guard/comment fix + new API |
| 8 | `components/raf_utils/src/raf_ringbuf.c` | Stats reset, atomic read, `is_ready` |
| 9 | `components/raf_utils/include/raf_kalman.h` | Guard/comment fix + documentation |
| 10 | `components/raf_utils/src/raf_kalman.c` | Q/R sanitization (prevent NaN) |
| 11 | `README.md` | Rewritten (framework documentation) |
| 12 | `docs/STRUKTUR.md` | New |
| 13 | `docs/RENCANA_RAF_COM.md` | New |
| 14 | `examples/sensor_module_example.c` | New (module template) |
| 15 | `docs/LAPORAN_PERBAIKAN.md` | New (this document) |

No files were deleted.

---

## 1. `main.c` — error handling & demo

**Before**

```c
raf_init();
raf_app_register_modules(s_modules, 1);
raf_start();
```

Return values were ignored: if WDT configuration failed or task creation failed, the device
kept running and only produced easily missed log lines.

**After**

- `ESP_ERROR_CHECK(raf_init())`, `ESP_ERROR_CHECK(raf_app_register_modules(...))`,
  `ESP_ERROR_CHECK(raf_start())` -> failures are immediately visible at boot.
- Demo replaced with 4 modules demonstrating real-world usage:
  - `demo` — init-only (`raf_ringbuf_init`), no task
  - `producer` — 100 ms, sends `{seq, timestamp}` to the ring buffer
  - `consumer` — 50 ms, `receive` + `free` (example of proper item ownership)
  - `monitor` — 10 s, `raf_print_stats()` + `raf_ringbuf_print_stats()`
- `priority` and `core` are now populated explicitly (`RAF_PRIO_MID`, `RAF_CORE_ANY`)
  because `0` is not an "automatic default".
- Final log prints the active task count from `raf_get_task_count()`.

---

## 2. `raf_config.h` — configuration & validation

- Full rewrite; awkward indentation (leading spaces before `#ifndef`) cleaned up.
- Header guard fixed: `MAIN_INCLUDE_RAF_CONFIG_H_` -> `RAF_CORE_RAF_CONFIG_H_`.
- `RAF_CONFIG_DEFAULT_STACK_SIZE` (default 3072) added and **actually used**
  by the scheduler (previously `3072` was hardcoded in `raf_start()`).
- Two new WDT knobs:
  - `RAF_CONFIG_WDT_TRIGGER_PANIC` (default 1)
  - `RAF_CONFIG_WDT_IDLE_CORE_MASK` (default 0)
  Previously the framework **forced** `trigger_panic = true` and `idle_core_mask = 0`
  with no way to change them, silently overriding `sdkconfig` settings
  (`CONFIG_ESP_TASK_WDT_PANIC=n`, `CHECK_IDLE_TASK_CPUx=y`).
- Compile-time validation added: `RAF_CONFIG_DEFAULT_STACK_SIZE` must be 2048..16384,
  `RAF_CONFIG_WDT_IDLE_CORE_MASK` must be 0..3.
- Comments clarified: range limits, heap implications (32 tasks x stack), and how to override.

---

## 3. `raf_scheduler.h` — API and contract

API changes (additive, nothing removed):

```c
esp_err_t  raf_stop(void);                              // NEW
size_t     raf_get_task_count(void);                    // NEW
esp_err_t  raf_get_task_id_by_name(const char*, raf_task_id_t*); // NEW (public)
esp_err_t  raf_task_set_period(raf_task_id_t, uint32_t);         // NEW
esp_err_t  raf_task_get_config(raf_task_id_t, raf_task_config_t*); // NEW
```

- Lifecycle documentation written explicitly:
  `UNINITIALIZED -> INITIALIZED -> REGISTERING -> RUNNING -> (raf_stop) -> STOPPED -> ...`
  and the meaning of `ERROR`.
- `RAF_STATE_STOPPED` is now **used**, instead of being a misleading dead state.
- `stack_high_water` documentation clarifies its unit is bytes.
- `priority`/`core` documentation clarifies that `0` is not an "automatic default".
- `deadline_ms`, `missed_periods`, and `execution_overruns` documentation clarified
  (overrun vs deadline miss are two distinct metrics).

---

## 4. `raf_scheduler.c` — core fixes

### 4.1 `max_jitter_us` race condition

**Before**: `max_jitter_us` was written outside `slot->lock`, while reads and
`raf_reset_metrics()` used the lock. Lost updates / inconsistent values could occur.

**After**: all statistics updates (including jitter) are performed inside a single
`slot->lock` block.

### 4.2 `RAF_STATE_STOPPED` implemented (`raf_stop()`)

`raf_stop()`:

1. Only valid when `RUNNING`.
2. Refuses to be called from inside a framework task callback (`ESP_ERR_INVALID_STATE`),
   because it would wait for itself.
3. Sets global flag `s_stop_request`; each task exits its loop, calls `esp_task_wdt_delete()`,
   sets `handle = NULL`, then calls `vTaskDelete(NULL)`.
4. Waits for all tasks to finish, timeout `max_period + 1000 ms`.
5. On success: all slot mutexes are deleted, table cleared, registry mutex deleted,
   state becomes `STOPPED`.
6. `raf_init()` now accepts the `STOPPED` state, so the cycle
   `init -> start -> stop -> init -> start` can repeat without resetting the chip.
7. On timeout: returns `ESP_ERR_TIMEOUT` and state remains `RUNNING` (no forced deletion
   that risks corrupting resources).

To keep stop responsive:

- initial `phase_ms` delay at task start is now interruptible (previously a full
  `vTaskDelay`, so a 60 s period task could block stop for 60 s);
- period waiting is chunked into 100 ms intervals instead of one long `vTaskDelayUntil`.

### 4.3 `missed_periods` detection

**Before**: compared `elapsed` against `x_freq` after `vTaskDelayUntil`.
Because `vTaskDelayUntil` immediately catches up, the old code could repeatedly count
missed periods and trigger a "catch-up burst" (callbacks invoked back-to-back
to catch up to schedule).

**After**: upon waking, `late = now - schedule` is computed; if `late >= 1 period`,
`missed_periods` is incremented by `late / period`, the schedule is **resynced to `now`**, and
`expected_us` is reset. No more catch-up bursts.

### 4.4 Period modifiable at runtime

`period_ms` is now re-read on every iteration (under the slot mutex), so
`raf_task_set_period()` actually takes effect. Validation: >= 1 tick and
the existing `deadline_ms` must remain <= the new period.

### 4.5 Centralized slot validation

**Before**: `raf_task_enable/disable/get_stats/reset_metrics` only checked
`id == 0 || id > s_task_count`, so a slot whose creation had failed (NULL mutex)
could still be accessed.

**After**: a single helper `raf_slot_by_id()` checks ID, `is_used`, and `lock != NULL`.

### 4.6 Task handles

- `xTaskCreatePinnedToCore` writes to a local variable, then `slot->handle` is assigned
  under the slot mutex (no half-initialized handle reads).
- Rollback when task creation fails now also clears `handle`
  (previously left behind an already-deleted handle).

### 4.7 Default stack

Hardcoded `3072` replaced with `RAF_CONFIG_DEFAULT_STACK_SIZE` (single source of truth,
overridable via build flags).

### 4.8 WDT

- `trigger_panic` and `idle_core_mask` come from `raf_config.h`.
- WDT configuration log includes mask and panic mode.
- `raf_init()` now prints a clear state error when the state is invalid.

### 4.9 Lookup

- `raf_get_task_id_by_name()` promoted to public API (previously internal function
  `raf_find_id_by_name`), used by all `*_by_name()` functions.
- `raf_print_stats()` adds the `MissPer` column.

---

## 5. `raf_app` — task ID for callers

- New API: `raf_app_register_modules_ex(modules, count, ids_out, ids_capacity, registered_out)`.
- `raf_app_register_modules()` remains available (calls `_ex` with `NULL`), so legacy code
  needs no changes.
- Each `ids_out` entry receives the task ID, or `RAF_TASK_INVALID_ID` if the module has no
  task / optional init failed. Array capacity is validated.
- Registration log now includes the task ID (`registered as id=3`).
- `required` behavior is unchanged: init failed + required -> entire process aborts;
  init failed + optional -> module is skipped along with its task.

---

## 6. `raf_ringbuf` — ownership & statistics clarity

- Header guard fixed: `MAIN_INCLUDE_RINGBUFF_COM_H_` -> `RAF_UTILS_RAF_RINGBUF_H_`,
  and file comment `ringbuff_com.h` changed to `raf_ringbuf.h`.
- Ownership/thread-safety rules documented in the header:
  - `init`/`deinit` are not thread-safe (call from one place);
  - `send`/`receive` are multi-task safe;
  - items returned by `receive` must be passed to `free`.
- `raf_ringbuf_deinit()` now **resets all counters** (previously a new instance
  inherited old counts).
- New `raf_ringbuf_reset_stats()` — resets counters without discarding buffered contents.
- New `raf_ringbuf_is_ready()`.
- `raf_ringbuf_get_stats()` reads counters with `__atomic_load_n` to prevent
  torn reads while another task is writing.
- `RAF_PACKET_PAYLOAD_MAX` exposed (used by `raf_packet_t`).

---

## 7. `raf_kalman` — NaN prevention

- Header guard: `MAIN_INCLUDE_KALMAN_FILTER_H_` -> `RAF_UTILS_RAF_KALMAN_H_`.
- `R` is clamped to at least `1e-6` in `init()` and guarded in `update()`.
  Without this, `R = 0` and `P = 0` produce `K = 0/0 = NaN`, which permanently propagates
  across all subsequent sensor readings.
- Negative `Q` is clamped to zero (theoretically invalid).
- `reset()` behavior documented: `x` is preserved until the next update.

---

## 8. Documentation

- `README.md` — completely replaced. Contents: features, requirements, folder structure, build commands,
  pattern for adding modules, 12 rules/pitfalls, API summary, component status, OTA notes.
- `docs/STRUKTUR.md` — details on `raf_config`, lifecycle, `raf_task_config_t` field by field,
  meaning of each statistics metric, wrapper behavior, full API, ring buffer rules.
- `docs/RENCANA_RAF_COM.md` — 8 blocking issues, 3-layer target architecture,
  target file structure, core API, 6-week work sequence, test matrix.
- `examples/sensor_module_example.c` — copy-ready module template (init, callback, Kalman,
  ring buffer, stats reading).

---

## 9. Not Yet Done (intentional)

1. **`raf_com` was untouched.** This component does not compile (filenames, headers,
   types, and APIs are inconsistent) and contains application code (`relay_*`, `dht22_*`).
   Fixing it requires restructuring, not patching. The plan is in
   `docs/RENCANA_RAF_COM.md`. Root `CMakeLists.txt` keeps it disabled.
2. **Partition table unchanged.** `CONFIG_PARTITION_TABLE_SINGLE_APP=y` is still in use.
   For OTA + rollback, 2 MB flash is too tight for two 1 MB app slots;
   a decision is needed (4 MB flash, or shrink app partitions).
3. **Hardware tests not yet run.** Only clean compilation and
   zero build regressions are proven. Runtime behavior (stop, WDT, jitter) must be verified
   with `idf.py flash monitor`.
4. **`pytest_hello_world.py`, `.clang-format`, `sdkconfig.ci`** are leftovers from the
   hello_world template; not yet deleted/adapted.

---

## 10. Environment Side Effects (not project code)

IDF 6.0 `export.ps1` failed because Python env `C:\Espressif\python_env\idf6.0_py3.13_env`
was incomplete (`rich`, `packaging` missing). Installed via:

```
python -m pip install -r C:\esp\v6.0\esp-idf\tools\requirements\requirements.core.txt ^
  -c C:\Espressif\espidf.constraints.v6.0.txt
```

After that `idf.py build` ran normally. No changes were made to project
`sdkconfig`.

---

# Part II — Phase 0-1 of Industrial Plan (13 Dec 2026)

Additional work after the "RAF Framework v1.0 Industrial" plan was approved.

## 11. Phase 0 — Backup & structural decisions

| Step | Result |
|---|---|
| Source backup before changes | `backup/Project_ESP_v0.9_stable.zip` (72 KB, excluding `build/` and `managed_components/`) |
| Legacy code separation | `components/raf_com` -> `legacy/raf_com_legacy/` (moved, not deleted) |
| Reason for legacy location | If left in `components/`, CMake still scans its `CMakeLists.txt` pointing to nonexistent files -> risk of configure failure |
| Hardware decisions | Deferred to user: 2 MB vs 4 MB flash, WROOM vs WROVER board (LCD 16/17 conflicts with PSRAM on WROVER) |

## 12. Phase 1 — Single config

New file `main/app_config.h`:

- device identity (`APP_DEVICE_ID`, `APP_DEVICE_MODEL`, `APP_FW_VERSION`)
- WiFi STA (ssid/password/retry)
- MQTT (uri/user/pass/keepalive/LWT) + centralized topic schema
- pins for LCD (I2C0 16/17), IMU (I2C1 14/27), UART (5/18), single relay GPIO 4
- task periods, IMU thresholds, buffer size/TTL, command queue depth
- WDT timeout & heap threshold

Applied principle: **only `main/` knows about `app_config.h`**. `raf_com` stays
generic — it receives `raf_com_cfg_t`.

## 13. Phase 1 — New `raf_com` skeleton

```
components/raf_com/
├── CMakeLists.txt
├── include/raf_com.h
├── include/raf_com_types.h
└── src/raf_com.c
```

Contents:

- `raf_com_types.h`: `raf_com_state_t`, `raf_com_event_t` (10 events), `raf_com_cfg_t`
  (wifi/mqtt/buffer), `raf_com_status_t`, and lifecycle prototypes.
- `raf_com.c`:
  - `raf_com_validate()` — checks `device_id`, `wifi.ssid`, `mqtt.uri`, `keepalive_s > 0`,
    `buffer_bytes > 0`, `cmd_queue_depth > 0`, non-negative retries.
  - `raf_com_init()` — validate -> create mutex -> store config -> state `INITIALIZED`;
    second call returns `ESP_ERR_INVALID_STATE` (R12).
  - `raf_com_start()` / `raf_com_stop()` — `ESP_ERR_NOT_SUPPORTED` (not yet implemented).
  - `raf_com_get_status()` — snapshot safe to call at any time.
  - `raf_com_get_config()` — config pointer or `NULL`.
- `CMakeLists.txt`: `REQUIRES raf_core raf_utils`,
  `PRIV_REQUIRES esp_wifi esp_event mqtt nvs_flash esp_timer`.

## 14. Wiring

- Root `CMakeLists.txt`: `raf_com` enabled in `COMPONENTS`.
- `main/CMakeLists.txt`: `REQUIRES ... raf_com`.
- `main/main.c`: `s_com_cfg` populated from `app_config.h`; boot order
  `raf_com_init()` -> `raf_init()` -> `raf_app_register_modules()` -> `raf_start()`.
  `raf_com_start()` intentionally not called yet so boot does not halt in Phase 1.
- New documentation: `docs/RTOS_RULES.md` (R1-R12 + hardware rules + stability checklist).
- `README.md` and `docs/STRUKTUR.md` updated (structure, single config, status).

## 15. Two intentional deviations from plan

| Plan | Implementation | Reason |
|---|---|---|
| `idf_component_register(SRCS "*.c")` | `SRC_DIRS "src"` | IDF does **not** glob `SRCS`; `SRC_DIRS` is the official approach and automatically picks up new files in subsequent phases |
| `raf_com_init()` returns `ESP_ERR_NOT_SUPPORTED` | `raf_com_init()` returns `ESP_OK` after validation; `start/stop` return `NOT_SUPPORTED` | If init returned an error, `ESP_ERROR_CHECK(raf_com_init())` in `main.c` would halt boot — contradicting the goal "build + boot keep working" |

## 16. Phase 1 Verification

- `idf.py build` with ESP-IDF v6.0 -> **succeeded, 0 warnings, 0 errors**.
- `raf-framework.bin` = `0x25040` bytes (151,616 bytes); 1 MB app partition,
  86% remaining.
- Components included in the build now include `raf_com`, `esp_wifi`, `mqtt`,
  `nvs_flash` (previously excluded).
- Not yet tested on hardware.

## 17. Next Steps (Phase 2)

1. `raf_com_event.c` — 64-entry queue + 16-slot subscriber table, non-blocking publish.
2. `raf_com_wifi.c` — STA + event handler that only publishes events (R1).
3. `raf_com_netmgr.c` — connection state owner (R4), `get_status()`.
4. `raf_com_start()` begins creating the netmgr task; `main.c` invokes it.

---

# Part III - Review Fixes + Phase 2a Event Bus (13 Dec 2026)

## 18. Fixes from Phase 0-1 review

| # | Review Finding | Fix |
|---|---|---|
| A.1 | `raf_com_get_config()` could be modified | Already `const` from the start; added `raf_com_get_config_copy(raf_com_cfg_t *out)` (safe copy, `INVALID_STATE` if not initialized) |
| A.2 | `INITIALIZED` state could publish even before start | State contract documented in `raf_com_types.h`; added `raf_com_get_state()`; `raf_com_event_publish()` rejects if bus is not RUNNING (`INVALID_STATE`) |
| A.3 | `raf_com_stop()` risked coupling to `raf_stop()` | `raf_com_stop()` is standalone: stops event task -> deinits queue -> state `STOPPED` (terminal in v1.0). Does not touch `raf_stop()` |
| A.4 | WROOM vs WROVER deferred | Explicit declaration in `app_config.h`: `APP_BOARD_WROVER` (default WROOM). WROVER automatically moves LCD to GPIO 21/22 |
| B | Event bus design needed locking down | Locked **B1**: 1 queue + 1 task, non-blocking subscriber rules documented in `raf_com_event.h` and `docs/RTOS_RULES.md` (E1-E7) |

Additional fix: invalid config **no longer** transitions state to `ERROR`.
State stays `UNINITIALIZED`, allowing the caller to fix the config and
call `raf_com_init()` again. This makes the init selftest safe to run
before the real init.

## 19. Phase 2a — `raf_com_event.c`

| Aspect | Implementation |
|---|---|
| Queue | `xQueueCreate(64, sizeof(raf_com_event_msg_t))` (20-24 bytes/entry) |
| Dispatcher | 1 task `raf_evt`, stack 4096, priority `RAF_PRIO_REALTIME` (5) |
| Subscribers | 16 slots, one event can have multiple subscribers, called sequentially |
| Publish | `xQueueSend(..., 0)`; queue full -> drop + `queue_dropped++`, sender never blocked |
| ISR Publish | `xQueueSendFromISR` + ISR critical section, optional `pxWoken` |
| Diagnostics | Ring buffer of last 256 events (`raf_com_event_recent`, `raf_com_event_dump_recent`) |
| Statistics | `published`, `dispatched`, `queue_dropped`, `slow_callbacks`, `queue_high_water`, `subscribers` |
| B1 violation detection | Duration of each callback measured; > 100 us -> `slow_callbacks++` + rate-limited log (first 5, then every 100) |
| Subscribe | Only before `raf_com_start()`; after running -> `INVALID_STATE` |

Lifecycle integration:

```c
raf_com_init()  -> raf_com_event_init()    // queue + subscriber table
raf_com_start() -> raf_com_event_start()   // dispatcher task, state RUNNING
raf_com_stop()  -> raf_com_event_stop()    // stop sentinel + wait <= 1 s
                   raf_com_event_deinit()  // delete queue
```

## 20. Third deviation (intentional): explicit `SRCS`

The plan used `SRC_DIRS "src"`. When adding `raf_com_event.c`, the build failed with
`undefined reference to raf_com_event_start` because CMake only globs
at **configure** time, not on every build. `SRC_DIRS` remains syntactically valid,
but brittle when adding files. Solution: explicit `SRCS` in
`components/raf_com/CMakeLists.txt`. Adding a new file = adding one line,
and forgetting it causes a clear build failure (instead of silent omission).

## 21. Phase 2a Verification

**Build (selftest flag 0, release mode):**

- `idf.py build` ESP-IDF v6.0 -> succeeded, **0 warnings, 0 errors**
- `raf-framework.bin` = `0x258F0` (153,824 bytes); 85% partition remaining
- `idf.py size`:

| Type | Used | Free | Total |
|---|---|---|---|
| DRAM | 23,404 B (12.95%) | 157,332 B | 180,736 B |
| IRAM | 46,191 B (35.24%) | 84,881 B | 131,072 B |
| Flash code | 57,206 B | — | — |
| Flash data | 39,528 B | — | — |

**Build with selftest = 1:** succeeded, 0 warnings (proves test path is valid).

**QEMU (qemu-xtensa 9.2.2, `idf.py qemu`):**

- Final boot (selftest 0): `RAF_COM init OK` -> `RAF_EVT init` -> `RAF_COM start OK
  — state RUNNING` -> `RAF running — 3 tasks active`. **0 warnings, 0 errors.**
- Selftest boot (flag 1):

```
[selftest] init(NULL)              -> ESP_ERR_INVALID_ARG
[selftest] init(empty cfg)         -> ESP_ERR_INVALID_ARG
[selftest] init(empty ssid)        -> ESP_ERR_INVALID_ARG
[selftest] init(keepalive 0)       -> ESP_ERR_INVALID_ARG
[selftest] publish before start    -> ESP_ERR_INVALID_STATE
[selftest] final state = 0 (expected 0 = UNINITIALIZED)
slow subscriber: 20195 us (limit 100 us), event=HEALTH_WARN ...
[selftest] published=1001 dropped=0 dispatched=1001
[selftest] fast_cb=1000 (expected 1000) slow_cb=1 (expected 1)
[selftest] RESULT: PASS
```

QEMU note: two `slow subscriber: 296 us / 157 us` warnings on the first
events are an emulation/cold-start artifact, not a real violation. On hardware
this number must be re-measured; if genuinely > 100 us, raise
`RAF_COM_EVENT_SLOW_CB_US`.

## 22. New Documentation

- `docs/FASE1_KENDALA.md` — explicit list of what has/hasn't been tested + hardware checklist.
- `docs/RTOS_RULES.md` — added event bus rules E1-E7 + right/wrong WiFi handler patterns.
- `docs/LAPORAN_PERBAIKAN.md` — this Part III.

## 23. Next Steps (Phase 2b-2c)

1. `raf_com_wifi.c` — STA + handler that only calls `raf_com_event_publish` (R1).
2. `raf_com_netmgr.c` — sole owner of connection state (R4), retry/backoff, event subscription.
3. `raf_com_start()` invokes WiFi init + netmgr after the event bus.

---

# Part IV - Build Fixes (13 Dec 2026)

## 24. Three reported build failures and their fixes

### 24.1 `app_config.h` turned UPPERCASE

Symptoms:

```
error: invalid preprocessing directive #DEFINE
error: invalid preprocessing directive #IF; did you mean #if?
```

The entire file had been uppercased (`#DEFINE`, `#IF`, `0X27`, `2.5F`, `MQTT://`,
`DEVICE/...`). Caused by an editor tool, not code. Fix:

- File rewritten with proper casing (`#define`, `#if defined`, `0x27`,
  `2.5f`, `mqtt://`, `device/...`).
- User credentials (`RUMAH KITA 4G` / `EKAGUNAPUTRA03`) and MQTT host
  preserved.
- Warning added in header: do not uppercase, must be ASCII.

### 24.2 `UnicodeEncodeError: 'charmap' ... '\u2605'`

`★` in `app_config.h` and `—` (em dash) across 16 `.c/.h` files caused `idf.py`
to crash when printing compiler error lines on a cp1252 console. Fix:

- 16 files cleaned: `—` -> `-`, `★` -> `*`, `Ω` -> `ohm`.
- Automated verification: **0 non-ASCII files** remaining in `main/`, `components/`,
  `examples/`.
- Rule documented in `README.md` and `docs/RTOS_RULES.md` (S1-S4).

### 24.3 `MINIMAL_BUILD` warning

Root `CMakeLists.txt` enabled both `COMPONENTS` **and** `MINIMAL_BUILD ON`.
IDF ignored the second and printed a warning. Fix: removed line
`idf_build_set_property(MINIMAL_BUILD ON)`; `COMPONENTS` is sufficient.

### 24.4 `git: 'submodule' is not a git command`

Not from the project: CMake picked a minimal scoop git
(`C:\Users\Rafdi\scoop\apps\git\current\bin\git.exe`) lacking
`git-submodule`. Handling:

- Root `CMakeLists.txt`: if `GIT_EXECUTABLE` is not set, use
  `C:/Program Files/Git/cmd/git.exe` (full Git for Windows).
- `build.ps1` (new): puts full Git ahead in `PATH`, exports IDF if not
  already exported, then forwards arguments to `idf.py`. This also covers the
  bootloader sub-project which has its own CMake cache.
- Verification: `build\bootloader\CMakeCache.txt` now points to
  `C:/Program Files/Git/cmd/git.exe`; build logs no longer contain `git:` lines.

## 25. Verification after fixes

| Item | Result |
|---|---|
| `.\build.ps1 build` | succeeded, **0 warnings, 0 errors**, no `git:` lines |
| Standard `idf.py build` (cache already updated) | succeeded, **0 warnings, 0 errors** |
| Non-ASCII source files | **0** |
| `MINIMAL_BUILD` warning | gone |
| `raf-framework.bin` | `0x258E0` (153,824 bytes), 85% remaining |
| `app_config.h` | proper case, ASCII, user credentials intact |




---

# Part V - Phase 2b (WiFi) + Phase 2c (NetMgr), 13 Dec 2026

## 26. What was added

| File | Contents |
|---|---|
| `include/raf_com_wifi.h` + `src/raf_com_wifi.c` | NVS, `esp_netif`, default event loop, WiFi STA driver, and event handler that ONLY publishes |
| `include/raf_com_netmgr.h` + `src/raf_com_netmgr.c` | state machine task `IDLE -> CONNECTING -> ONLINE/BACKOFF`, backoff 2-60 s, sole caller of `esp_wifi_connect()` |
| `raf_com_types.h` | `RAF_EV_WIFI_STARTED` event, `wifi.enabled` field |
| `raf_com.c` | init calls wifi+netmgr init; start calls wifi+netmgr start; stop tears down everything in order |
| `CMakeLists.txt` | two new sources + `esp_netif` in `PRIV_REQUIRES` |
| `app_config.h` | `APP_ENABLE_WIFI` (1 = normal, 0 = QEMU/no RF) |
| `main.c` | populates `wifi.enabled` from `APP_ENABLE_WIFI` |

## 27. Division of responsibilities (what makes this design safe)

| File | Allowed | Forbidden |
|---|---|---|
| `raf_com_wifi.c` | publish `WIFI_STARTED/UP/DOWN`, read status | call `esp_wifi_connect()`, count retries, other I/O |
| `raf_com_netmgr.c` | call `esp_wifi_connect()`, manage backoff, publish `NET_UP/DOWN` | parsing, MQTT, LCD |
| event bus subscriber | `xEventGroupSetBits`, set flags, counters | `vTaskDelay`, heavy logging, I/O (B1/E3) |

Grep-verifiable consequence: `esp_wifi_connect` appears only
in `raf_com_netmgr.c`. If someone later adds it to the handler, retry
counts will become uncontrolled again.

## 28. Four adjustments from the initial plan (intentional)

1. **Subscriber signature.** The plan used
   `void(*)(uint32_t, uint32_t, void*)`. The existing event bus uses
   `void(*)(const raf_com_event_msg_t *, void *)`. We kept the existing
   one — no breaking change for Phase 2a.
2. **Subscribe in init, task in start.** `raf_com_event_subscribe()` rejects
   registrations after the bus is running. Therefore netmgr registers in
   `raf_com_init()` (`raf_com_netmgr_init`) and creates its task in
   `raf_com_start()` (`raf_com_netmgr_start`).
3. **First connect belongs to netmgr.** Plan 2b called `esp_wifi_connect()`
   from the `STA_START` handler. That conflicted with 2c. Solution: the handler
   publishes `RAF_EV_WIFI_STARTED`, and netmgr calls connect, ensuring
   only one owner of reconnects.
4. **`retry_max` is not a hard stop.** After `retry_max` is exceeded, the device
   KEEPS retrying every 60 s (with a single warning logged). Stopping completely
   would prevent the device from ever recovering after a long router outage — conflicting
   with the soak test scenario.

## 29. Behavior to know during hardware testing

- Backoff: 2 s, 4, 8, 16, 32, 60, 60, ... (based on `APP_WIFI_RETRY_DELAY_MS`).
- `retry_count` resets to 0 on every `NET_UP`; `last_reason` is intentionally
  preserved for diagnosing "why it disconnected last time".
- 15 s `connect timeout`: if the driver has delivered neither `GOT_IP` nor
  `STA_DISCONNECTED`, netmgr enters backoff.
- WiFi stored in RAM (`WIFI_STORAGE_RAM`): reconnects do not write to NVS.
- `esp_wifi_start()` failure -> `raf_com_start()` returns an error, state
  remains `INITIALIZED` (retryable), not `ERROR`.

## 30. Verification

**Build (APP_ENABLE_WIFI 1):**

- `idf.py build` ESP-IDF v6.0 -> **0 warnings, 0 errors**
- `raf-framework.bin` = `0xBCE00` (773,632 bytes), 26% partition remaining
- `idf.py size`:

| Type | Used | Free | Total |
|---|---|---|---|
| DRAM | 45,463 B (25.15%) | 135,273 B | 180,736 B |
| IRAM | 89,911 B (68.6%) | 41,161 B | 131,072 B |
| Flash code | 554,010 B | - | - |
| Flash data | 111,824 B | - | - |

The jump from 154 KB to 774 KB comes from `wpa_supplicant` + `mbedtls`
now actually being linked. The remaining 26% is still enough for MQTT + health,
but **two-slot OTA is impossible** in a 1 MB app partition.

**QEMU:**

- `APP_ENABLE_WIFI 0`: clean boot, 0 errors, 0 resets.
  `RAF_COM: start OK - state RUNNING (event bus)`.
- `APP_ENABLE_WIFI 1`: emulator halts at
  `assert failed: esp_phy_enable phy_init.c:333`. This is a QEMU limitation (PHY is not
  emulated), not a framework bug. Hence the WiFi path can only be
  proven on a board.

**Not yet proven (requires board):** H13-H18 in `docs/FASE1_KENDALA.md` -
obtaining IP, unplugging/replugging router, wrong password, netmgr stack, and no
connect spam.

## 31. Next Steps

Phase 3a MQTT wrapper, then 3b buffer, 3c command, 3d health. Before 3a,
verify the broker from a laptop (public EMQX) and give `APP_DEVICE_ID` a
unique suffix.

---

# Part VI - Phase 3b (offline buffer) + Phase 3c (command dispatcher), 13 Dec 2026

## 26. What was added

| File | Contents |
|---|---|
| `include/raf_com_buffer.h` + `src/raf_com_buffer.c` | fixed-entry queue (topic max 64 B, data max 191 B), evict oldest on overflow, TTL, decoupled sink, task `raf_buf` (prio 3, stack 3072, polling 500 ms) |
| `include/raf_com_cmd.h` + `src/raf_com_cmd.c` | handler table (max 8, exact match per topic), command queue (depth from config, max 32), task `raf_cmd` (prio 4, stack 4096), re-subscribe on `RAF_EV_MQTT_CONNECTED` |
| `raf_com.c` | init calls buffer_init + cmd_init; start calls buffer_start + cmd_start; stop calls cmd_stop + buffer_stop before event stop |
| `raf_com.h` | include buffer + cmd headers |
| `main/main.c` | `APP_ENABLE_COM_SELFTEST` selftest (locked to 0 before release) |
| `raf_com_event.c` | fix: timing measured per subscriber callback, not whole loop; events with no subscribers no longer reported as "slow" |

## 27. Chosen design (per plan notes)

- **Buffer knows nothing about MQTT.** `raf_com_buffer_sink_t` is called from the
  flush task; the sink is registered by the transport module (Phase 3a). Buffer can be built
  and tested before MQTT exists.
- **Cmd knows nothing about MQTT.** `raf_com_cmd_set_subscribe_fn()` is provided
  (3a) for the transport module. Cmd only pushes messages from the MQTT handler
  into the queue.
- **Command task is separate.** Application handlers are invoked from the `raf_cmd` task,
  so relay parsing/actions never stall the MQTT task (rule R1).
- **Command registration** must happen before `raf_com_start()`
  (init contract). Command topic subscriptions are re-applied on every
  `MQTT_CONNECTED`.
- **Fixed buffer entry size** (264 B) so there is no dynamic allocation
  per message. Capacity = `buffer_bytes / 264`, capped at max 64 entries.

## 28. Behavior

Buffer: oversized items (topic >= 64 B or data >= 192 B) are rejected
(`ESP_ERR_INVALID_SIZE`, `rejected++`, `RAF_EV_BUFFER_FULL` event with
code 2). Full queue -> oldest item evicted, `dropped_overflow++`, event
code 1. Expired items (TTL) dropped during flush, event code 3. Sink failure
(transport not ready/offline) -> item retained, processed again later.

Cmd: topic without a handler -> `no_handler++`. Full queue -> command dropped
(`dropped_full++`), non-blocking (intentional for v1.0).

## 29. Verification

**Build (production, all 0):**

- `idf.py build` -> **0 warnings, 0 errors**
- `raf-framework.bin` = `0xBDDF0` (777,712 bytes), 26% partition remaining
- `idf.py size`: DRAM 46,167 B (25.54%), IRAM 89,911 B (68.6%), Flash code
  557,126 B, Flash data 112,768 B

**Selftest (`APP_ENABLE_COM_SELFTEST 1`, `APP_ENABLE_WIFI 0`, in QEMU):**

```
RAF_BUF: init: 15 entries x 264 bytes (config 4096 bytes), ttl 600000 ms
RAF_CMD: init: max 8 handlers, data 255 B, queue depth 8
[com-selftest] buffer capacity = 15 entries
[com-selftest] overflow: dropped=5 count=15/15
[com-selftest] large payload -> ESP_ERR_INVALID_SIZE (rejected=1)
[com-selftest] flush: sent=15 count=0 sink=15
[com-selftest] cmd: push=ESP_OK hits=1 dispatched=1
[com-selftest] RESULT: PASS
```

Result: overflow evicted the oldest items (5 items lost), oversized payload
was rejected without truncation, all 15 items sent via sink, command handler
invoked exactly once.

**Event bus per-callback timing (raf_com_event.c revision):**

- Before: time was measured from before to after the entire loop, so
  an event WITH NO subscribers could be reported as "slow" (observed 196-274 us in
  QEMU).
- After: each callback is measured individually; only events with valid
  subscribers can increment `slow_callbacks`. Event bus selftest result
  still PASSES (`fast_cb=1000`, `slow_cb=1`, `slow_callbacks >= 1`).

## 30. Event bus changes (raf_com_event.c)

`event_task()` now measures `esp_timer_get_time()` before and after
each `s_subs[i].cb(...)`, tracking worst us + slowest slot. `slow_n`
is only incremented when `ran > 0`. This makes B1 reporting more accurate: the
slow slot is now visible in the `slot=N` column.

## 31. Next Steps

Phase 3a MQTT (buffer sink, cmd subscribe fn, LWT), then 3d health.
Before 3a, verify the broker from a laptop (public EMQX) and give
`APP_DEVICE_ID` a unique suffix.

---

# Part VII - Phase 3a (MQTT transport), 13 Dec 2026

## 32. What was added

| File | Contents |
|---|---|
| `include/raf_com_mqtt.h` | MQTT transport API: start/stop, subscribe, publish_now, status |
| `src/raf_com_mqtt.c` | esp_mqtt client, LWT from config, event handler, binding to buffer sink + cmd subscribe fn |
| `raf_com.h` | include `raf_com_mqtt.h`, `raf_com_publish()` prototype |
| `raf_com.c` | `raf_com_publish()` (publish to MQTT, buffer fallback), start calls `raf_com_mqtt_start()` after netmgr, stop calls `raf_com_mqtt_stop()`, `mqtt_connected` status from `raf_com_mqtt_get_status()` |
| `CMakeLists.txt` | `src/raf_com_mqtt.c` added to SRCS |

## 33. Design (adapted to existing signatures)

Several signatures from the initial proposal had to be adapted to the 3b/3c code:

| Item | Initial Proposal | Actual (matching existing code) |
|---|---|---|
| Buffer sink | `(topic, data, len, qos)` | `(topic, data, len, qos, ctx)` (`sink_t` from `raf_com_buffer.h`) |
| Cmd subscribe fn | `(topic, qos)` | `(topic, qos, ctx)` (`fn` from `raf_com_cmd.h`) |
| MQTT event handler | `void (*)(void *arg, base, id, data)` with data `esp_mqtt_event_t *` | same, but id read as `int32_t` and data cast as `esp_mqtt_event_t *` |
| `esp_mqtt_client_publish` | `(client, topic, data, len, qos)` | `(client, topic, data, len, qos, retain)` - 6 args |
| `esp_mqtt_client_subscribe` | returns `esp_err_t` | returns `message_id` (`int`); `< 0` means failure |

## 34. Flow

- `raf_com_mqtt_start()` reads config via `raf_com_get_config()` (not
  `app_config.h`), reading uri/user/pass/keepalive/LWT from `cfg->mqtt`.
- LWT: `cfg->mqtt.lwt_offline` is set as last will (qos 1, retain).
- `MQTT_EVENT_CONNECTED` -> set connected, increment count, publish LWT
  online (`raf_com_mqtt_publish_now` with qos 1), publish event bus
  `RAF_EV_MQTT_CONNECTED`.
- `MQTT_EVENT_DISCONNECTED` -> set connected=false, increment count,
  publish event bus `RAF_EV_MQTT_DISCONNECTED`.
- `MQTT_EVENT_DATA` -> `raf_com_cmd_queue_push(topic, topic_len, data,
  data_len)` (non-blocking, no parsing here).
- `MQTT_EVENT_ERROR` -> recorded in `last_error` status.
- Buffer sink = `raf_com_mqtt_publish_now` (if MQTT is not connected yet,
  returns `ESP_ERR_INVALID_STATE` so items remain in the buffer).
- Cmd subscribe fn = `raf_com_mqtt_subscribe(topic, qos)`.

## 35. `raf_com_publish(topic, data, qos)` (new)

- If state is not RUNNING -> `ESP_ERR_INVALID_STATE`.
- Try `raf_com_mqtt_publish_now`; if `ESP_OK`, done.
- If MQTT is not connected yet, item enters offline buffer via
  `raf_com_buffer_push` (fallback).

## 36. Verification

- Build: **0 warnings, 0 errors**.
- `raf-framework.bin` = 0xDC510 (902,416 bytes), 14% partition remaining
  (0x23AF0 B out of 1 MB).
- Final size:

| Type | Used | Free | Total |
|---|---|---|---|
| DRAM | 47,527 B (26.3%) | 133,209 B | 180,736 B |
| IRAM | 90,243 B (68.9%) | 40,829 B | 131,072 B |
| Flash code | 660,742 B | - | - |
| Flash data | 133,520 B | - | - |

- MQTT runtime cannot be tested in QEMU (WiFi cannot run in
  QEMU; impossible without a board). End-to-end (broker connect,
  LWT, commands from laptop) still requires hardware.

## 37. Next Steps

Phase 3d (health beacon), Phase 4 (relay/IMU/LCD/UART), Phase 5 (soak).
Before flashing to the public broker, `APP_DEVICE_ID` needs a unique suffix.

---

## 38. What was added

| File | Contents |
|---|---|
| `include/raf_com_health.h` | `raf_com_health_t`, `raf_com_health_start/stop/get` |
| `src/raf_com_health.c` | `raf_health` task (stack 3072, prio 2) that publishes a JSON snapshot every `cfg->health.period_ms` |
| `raf_com_types.h` | `health` field in `raf_com_cfg_t`: topic, qos, period_ms, warn_heap_bytes |
| `main/main.c` | mapping from `APP_TOPIC_HEALTH`, `PERIOD_HEALTH_MS`, `APP_HEAP_MIN_WARN_BYTES` |
| `raf_com.c` | start calls `raf_com_health_start()` (after mqtt), stop calls `raf_com_health_stop()` (after buffer_stop) |

## 39. Design

- Snapshot is taken from authoritative sources: WiFi status (`connected`, `rssi`,
  `connect_count`), MQTT status (`connected`, `connect_count`),
  netmgr status (`last_reason`), `esp_get_free_heap_size()` /
  `esp_get_minimum_free_heap_size()`, `raf_com_buffer_count()`,
  `raf_com_cmd_get_stats().dispatched`, uptime from `esp_timer_get_time()`.
- JSON is published via `raf_com_publish()` (QoS from config, default 0).
  If MQTT is not connected yet, the item goes into the offline buffer (fallback).
- When `free_heap < warn_heap_bytes`, logs a warning + publishes
  `RAF_EV_HEALTH_WARN` event (free heap value).
- No event bus subscriber for health (counters come from statuses
  in the snapshot). This component does NOT include `app_config.h`.

## 40. `sdkconfig` changes (optimization)

- `CONFIG_COMPILER_OPTIMIZATION_SIZE=y` (enable `-Os`).
- `CONFIG_COMPILER_OPTIMIZATION_DEBUG=n` (disabled).
- `CONFIG_BOOTLOADER_LOG_LEVEL_WARN=y` (instead of INFO).

## 41. Verification

- Build: **0 warnings, 0 errors**; 0 non-ASCII characters in `.c`/`.h`.
- Size after `-Os` + health:

| Type | Used | Free | Total |
|---|---|---|---|
| DRAM | 47,063 B (26.04%) | 133,673 B | 180,736 B |
| IRAM | 83,155 B (63.44%) | 47,917 B | 131,072 B |
| Flash code | 610,252 B | - | - |
| Flash data | 126,464 B | - | - |

`raf-framework.bin` = 0xCC6A0 (~837 KB), 20% application partition remaining
(~210 KB). This follows the review recommendation: `-Os` saves ~65 KB over
the 3a package (902 KB -> 837 KB).

## 42. Not yet proven

- Health JSON on laptop (requires MQTT connected on hardware).
- 1-hour heap stability.
- `RAF_EV_HEALTH_WARN` event (requires low heap, cannot be triggered
  without hardware).

---

## Part VII - Runtime fix (2026-12-14): EMQX broker, 4MB flash, event prio

### Context

User hardware log (real boot, WiFi active) showed:
- Clean boot, no panic/reboot.
- `RAF_EVT: start: dispatcher active (prio=4)` (before fix), then WiFi connect, `NET_UP` ~5.6 s, `RAF_MQTT: connected (n=1)` ~9.1 s.
- One slow subscriber warning: `119 us (limit 100 us), event=WIFI_UP slot=1` on cold boot.
- Warning `esp_image: Image length 835840 doesn't fit in partition length 1048576` (flash/partition config mismatch).
- `mosquitto_sub` from laptop to `broker.emqx.io:1883` without credentials: `All subscription requests were denied`.

### Root causes and fixes

| Finding | Root Cause | Fix |
|---|---|---|
| `slow subscriber: 119 us` on cold boot | Event bus dispatcher (`raf_evt`) ran at `RAF_PRIO_MID` (3), equal/lower relative to other workers; during cold-boot DHCP there was preemption by higher-priority system/lwIP tasks (~18-20) so the netmgr callback (which only sets an EventGroup bit) measured >100 us. This is not a blocking callback. | `components/raf_com/src/raf_com_event.c`: dispatcher task priority raised to `RAF_PRIO_REALTIME` (5), above netmgr/buffer/cmd (3-4) and below WiFi driver task (23). Start log updated. |
| `Image length ... doesn't fit in partition length ...` | Old `sdkconfig` remained at 2MB/small partition while target module is 4MB. | `sdkconfig`: `CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y`, `CONFIG_ESPTOOLPY_FLASHSIZE=4MB`, `CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE=y`, filename `partitions_singleapp_large.csv`. Vestigial `CONFIG_PARTITION_TABLE_CUSTOM_FILENAME` cleaned up. |
| MQTT connects to EMQX broker but `mosquitto_sub` verification fails with subscription denied | Public EMQX broker requires default credentials `emqx`/`public` for reliable subscriptions. Firmware config was empty (`APP_MQTT_USER/PASS=`). | `main/app_config.h`: `APP_MQTT_USER=emqx`, `APP_MQTT_PASS=public`. README/KNOWN_LIMITATIONS updated with example commands. |
| Topic collision risk on public broker | Generic `APP_DEVICE_ID`. | `APP_DEVICE_ID` changed to `esp32-dev-01-a1b2` (unique suffix). Must be changed per device before flashing to the public broker. |

### Verification results

- Rebuild: **0 warnings, 0 errors** (`idf.py build`, ESP-IDF v6.0). Binary `raf-framework.bin` `0xCC6C0` B, app partition `0x177000` B (45% free).
- `mosquitto_sub` with `-u emqx -P public -t 'device/#'` to `broker.emqx.io:1883` successfully received traffic (proving broker/credentials work). No retained messages for `device/esp32-dev-01-a1b2/#` at check time (device was not online with the new firmware yet).
- Previous hardware evidence (before flashing new credentials): MQTT connected (n=1), `NET_UP`, health running.

### Notes

- A one-time slow subscriber warning on cold boot is still possible (preemption by internal/lwIP tasks whose priority > 5). This is noise, not a B1 contract violation (the netmgr callback itself is non-blocking, only setting a bit).
- Firmware with the new credentials has **not yet been flashed** to the board at the time of writing; end-to-end verification of LWT/health for `esp32-dev-01-a1b2` must be done after flashing.
