# Known Limitations (v1.0, Phase 3d)

Updated: 2026-12-14

This document summarizes known limitations in the current state of the codebase.

## 1. Public MQTT broker (dev only)

- Default broker: `broker.emqx.io:1883` (plain TCP, no TLS).
- The public EMQX broker requires default credentials: username `emqx`, password `public`.
  Without credentials, client subscribe/publish calls (e.g., `mosquitto_sub`) may be rejected
  with "All subscription requests were denied".
- `main/app_config.h` is pre-populated with EMQX default credentials for development.
- **Security risk**: public broker, no TLS, no per-device ACL. All messages
  on the public broker are visible to other clients. Do not send sensitive data.
- **Action before production**: switch to a private/self-hosted broker, enable TLS
  (`mqtts://`), use unique credentials per device, and enforce topic ACLs.

## 2. Device ID must be unique before flashing to a public broker

- Current `APP_DEVICE_ID`: `esp32-dev-01-a1b2` (example with suffix).
- Topics are derived from `APP_DEVICE_ID` (`device/<id>/health`, `/status`, `/cmd`,
  `/ota`, LWT `/online`). If two devices share the same ID on a public broker, messages
  and LWTs will collide.
- **Action**: change the suffix per device before flashing (e.g., 4 chars from MAC).

## 3. Flash / partitions

- `sdkconfig` is set to **4MB** flash (`CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y`) and
  **Single factory app, large** partition (`partitions_singleapp_large.csv`,
  app slot ~0x177000 = 1.5 MB).
- Dual-slot OTA (factory + ota_0 + ota_1) is **not yet** enabled. The 4MB flash
  decision has been made; OTA partitioning is deferred until Phase 6.
- Verify the physical module actually has 4MB. If using a 2MB module, lower
  the flash/partition configuration before flashing.

## 4. Event bus "slow subscriber" during cold boot

- The event bus dispatcher (`raf_evt`) runs at priority `RAF_PRIO_REALTIME` (5)
  so it is not preempted by worker tasks (netmgr/buffer/cmd at prio 3-4).
- One `slow subscriber: ~119 us` warning may still appear once during cold
  boot (around the DHCP window). This is caused by preemption from system/lwIP tasks
  (higher priority), not a blocking callback. It is treated as cold-boot
  noise, not a B1 violation.
- Definitive timing measurements must still be taken on hardware (QEMU is not
  representative).

## 5. Hardware verification incomplete

- Existing real evidence (user log, 2026-12-14): clean boot, WiFi connect,
  `NET_UP` ~5.6 s, `RAF_MQTT: connected (n=1)` ~9.1 s, health publish visible in
  log, no size-mismatch warnings.
- Not yet proven end-to-end from a laptop subscriber on this device:
  retained LWT `online 1` and health JSON payload received for
  `device/esp32-dev-01-a1b2/#` after flashing firmware with emqx/public credentials.
- Gates G6-G8 (unplug/replug router, real buffer overflow/flush, 1-hour soak) have not
  yet been executed.

## 6. v1.0 functional limitations

- Phase 4 (relay GPIO 4, IMU I2C1, LCD I2C0, UART) is not yet implemented.
- Phase 5 (24-hour soak, runtime stack watermark) has not yet been executed.
- Phase 6 (HTTP `/status`, `/diag/events`, OTA + rollback) is not yet implemented.
- `raf_com_stop()` is terminal in v1.0 (no full graceful restart).
- `main/app_config.h` currently contains real WiFi credentials (already committed in
  git history). Before making the repository public/shared, rotate the WiFi password or
  move credentials to a local mechanism (local `sdkconfig.defaults` / NVS
  provisioning) and scrub git history.

## 7. Tooling

- `mosquitto_sub`/`mosquitto_pub` are not in the default PATH; on the dev machine they live in
  `C:\Program Files\Mosquitto\`.
- To subscribe to `broker.emqx.io`, pass credentials: `-u emqx -P public`.
- `idf.py` builds require exporting IDF (`C:\esp\v6.0\esp-idf\export.ps1`) or the
  `.\build.ps1` wrapper.
