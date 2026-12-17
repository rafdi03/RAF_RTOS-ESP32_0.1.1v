# `raf_com` Restructuring Plan

Status: **Phase 1 completed, Phase 2a (event bus), 2b (WiFi), 2c (netmgr),
Phase 3b (offline buffer), 3c (command dispatcher), 3a (MQTT transport), 3d (health)
completed (13 Dec 2026)** - new component builds cleanly, single config is in place,
`raf_com_init()` + `raf_com_start()` work, non-blocking event bus is active
(queue 64, subscribers 16, recent 256), WiFi STA only publishes events,
netmgr owns all reconnect logic with 2-60 second backoff.
Offline buffer (bounded, evict oldest on overflow, TTL, decoupled sink) and command
dispatcher (command queue, separate handler task, re-subscribe on
`MQTT_CONNECTED`) are also in place. MQTT transport (client, LWT, buffer sink,
cmd subscribe fn) is implemented; `raf_com_publish()` adds fallback
to the buffer. Legacy code was moved to `legacy/raf_com_legacy/` for
reference only. Next: 3d (health), Phase 4, Phase 5, Phase 6.

The sections below are the full plan that still applies for Phases 3-6.

---

## 1. Blocking Issues

| # | Issue | Evidence |
|---|---|---|
| 1 | Filenames in CMakeLists do not match actual files | CMake requests `raf_com.c`, `raf_com_wifi.c`, `com_*`; actual files are `raf_com_hub.c`, `raf_wifi.c`, etc. |
| 2 | Missing headers | `raf_com.h` includes `raf_com_wifi.h`, `raf_com_gsm.h`, `raf_com_mqtt.h`, `raf_com_ota.h`, `raf_com_net_mgr.h` |
| 3 | Legacy header dependencies | sources include `main.h`, `COM.h`, `com_wifi.h`, `com_net_manager.h`, `com_gsm.h`, `com_mqtt.h`, `com_ota.h` |
| 4 | Old vs new APIs mixed | header `raf_com_mqtt_init()` vs source `com_mqtt_init(uri, id)`; `raf_com_mqtt_subscribe()` has no implementation |
| 5 | Out-of-sync types | `raf_net_manager.h` uses `com_net_iface_t`, whereas `raf_com_types.h` has `raf_net_iface_t` |
| 6 | Duplicate/misspelled config macros | `RAF_raf_com_gsm_APN`, `RAF_raf_com_RAF_COM_GSM_PIN_TX`, `WIFI_PASS_DEFAULT`, `GSM_PIN_RX` (undefined) |
| 7 | Application code leaks into framework | `raf_mqtt.c` calls `relay_*`, `dht22_*`, `ds18b20_*`, `tds_*`, `jsn_*`, `do_*` |
| 8 | No OTA slots | `CONFIG_PARTITION_TABLE_SINGLE_APP=y` -> `esp_ota_get_next_update_partition()` = NULL |

---

## 2. Target Architecture — 3 Layers

```
APPLICATION (team code)
-------------------------------------------------------------
LAYER 3: SERVICE   MQTT · HTTP server · OTA · Command dispatcher
                   Offline buffer · Remote log · NTP
-------------------------------------------------------------
LAYER 2: NET       WiFi · Ethernet · GSM · Net manager (failover)
-------------------------------------------------------------
LAYER 1: FIELDBUS  Modbus RTU/TCP · CAN · LoRa · BLE · ESP-NOW
-------------------------------------------------------------
CORE: Event bus · Config · Health · Time
```

Non-negotiable rules:

1. **The framework knows nothing about the application domain.** No `relay_*`, `dht22_*`,
   or `jsn_*` in `raf_com`. Application interaction goes through callback registration.
2. **One layer = one responsibility.** WiFi knows nothing about MQTT. MQTT knows nothing
   about which interface is active. Both communicate through the net manager.
3. **All statuses are read via `_get_status()`**, not global variables.
4. **Every module has `last_error` + timestamp**, queryable at runtime.

---

## 3. Target File Structure

```
components/raf_com/
├── CMakeLists.txt
├── Kconfig.projbuild
├── include/
│   ├── raf_com.h                 # umbrella
│   ├── raf_com_types.h
│   ├── raf_com_config.h
│   ├── raf_com_event.h
│   ├── raf_com_health.h
│   ├── raf_com_time.h
│   ├── net/
│   │   ├── raf_com_net.h
│   │   ├── raf_com_wifi.h
│   │   ├── raf_com_eth.h
│   │   ├── raf_com_gsm.h
│   │   └── raf_com_netmgr.h
│   ├── service/
│   │   ├── raf_com_mqtt.h
│   │   ├── raf_com_http.h
│   │   ├── raf_com_ota.h
│   │   ├── raf_com_cmd.h
│   │   ├── raf_com_buffer.h
│   │   ├── raf_com_log.h
│   │   └── raf_com_proto.h
│   └── fieldbus/
│       ├── raf_com_modbus.h
│       ├── raf_com_can.h
│       ├── raf_com_lora.h
│       ├── raf_com_ble.h
│       └── raf_com_espnow.h
└── src/
    └── raf_com_<module>.c
```

Naming convention: **`raf_com_<module>.c`**. No more `raf_wifi.c`.

---

## 4. Core API

```c
/* Init */
esp_err_t raf_com_init(void);
esp_err_t raf_com_start(void);

/* Event bus */
esp_err_t raf_com_event_subscribe(raf_com_event_t ev,
                                  raf_com_event_cb_t cb, void *arg);
esp_err_t raf_com_event_publish(raf_com_event_t ev, void *data, size_t len);
esp_err_t raf_com_event_dump_recent(raf_com_event_t *out, size_t max);

/* Network */
esp_err_t raf_com_wifi_configure(const raf_com_wifi_cfg_t *cfg);
esp_err_t raf_com_gsm_configure(const raf_com_gsm_cfg_t *cfg);
esp_err_t raf_com_netmgr_set_priority(raf_com_iface_t pri,
                                      raf_com_iface_t fallback);
raf_com_netmgr_status_t raf_com_netmgr_get_status(void);

/* MQTT */
esp_err_t raf_com_mqtt_configure(const raf_com_mqtt_cfg_t *cfg);
esp_err_t raf_com_mqtt_publish(const char *topic, const void *data,
                               size_t len, int qos);
esp_err_t raf_com_mqtt_subscribe(const char *topic,
                                 raf_com_mqtt_cb_t cb, void *arg);
raf_com_mqtt_status_t raf_com_mqtt_get_status(void);

/* OTA */
esp_err_t raf_com_ota_start_url(const char *url);
raf_com_ota_status_t raf_com_ota_get_status(void);

/* HTTP diag: /status /stats /diag/events /log /health */
esp_err_t raf_com_http_start(uint16_t port);

/* Offline buffer */
esp_err_t raf_com_buffer_push(const char *topic, const void *payload,
                              size_t len, uint32_t ttl_ms);
esp_err_t raf_com_buffer_flush(void);
size_t    raf_com_buffer_count(void);

/* Command dispatcher */
esp_err_t raf_com_cmd_register(const char *cmd_name,
                               raf_com_cmd_handler_t handler, void *arg);

/* Health */
raf_com_health_t raf_com_health_get(void);
```

What **must not** exist in `raf_com`: `raf_com_relay_*`, `raf_com_dht22_*`,
`raf_com_sensor_*`, or direct access to the `mqtt_client` handle.

---

## 5. Execution Order (do not parallelize)

**Week 1 — Foundation**
1. Rename files to `raf_com_<module>.c`, fix CMakeLists. Verify build.
2. Consolidate config in `raf_com_config.h`, remove duplicate macros.
3. Create `raf_com_event.h/.c` (event bus).
4. Clean `raf_com_types.h` of remaining `com_*` leftovers.
5. Change partition table to `factory + ota_0 + ota_1`, enable rollback.

**Week 2 — Network**
6. Split `raf_wifi.c` -> `net/wifi` (STA + events only).
7. Move reconnect logic to `netmgr`, not inside WiFi.
8. Add `raf_com_netmgr_get_status()`.
9. GSM follows the WiFi pattern; failover via event bus.

**Week 3 — Service**
10. `raf_mqtt.c` -> `service/mqtt` without relay/sensor code.
11. `raf_com_buffer.h/.c` — offline buffer (using `raf_ringbuf`).
12. `raf_com_cmd.h/.c` — dispatcher.
13. MQTT publish while offline -> buffer, flush on reconnect.

**Week 4 — Observability**
14. `raf_com_health` + beacon task.
15. `raf_com_http` — `/status`, `/diag/events`, `/log`, `/health`.
16. `raf_com_log` — remote log.
17. `raf_com_time` — NTP.

**Week 5 — OTA + Hardening**
18. `raf_com_ota` using `raf_com_http` + netmgr.
19. OTA progress via MQTT `device/<id>/ota/status`.
20. Test rollback of broken firmware.

**Week 6 — Documentation + Examples**
21. `examples/industrial_gateway/`.
22. README + test matrix.

Estimate: 6-8 weeks alongside other work, 3-4 weeks full-time.

---

## 6. Minimal Test Matrix

| Scenario | Pass Criteria |
|---|---|
| WiFi drops -> GSM comes up | MQTT reconnects < 30 s, no data lost |
| GSM drops -> WiFi returns | failback occurs, buffer flushes |
| Broker down for 5 minutes | buffer > 0, flushes when broker comes up |
| Buffer overflow | evicts oldest, `BUFFER_FULL` event, no crash |
| Invalid OTA firmware | rolls back, device stays UP |
| Power loss at 50% OTA | boots normally, not bricked |
| 100 simultaneous commands | all dispatched |
| Run for 7 days | `min_free_heap` > 30 KB |
| Publish 1/sec for 30 days | NVS does not wear out / fill up |

---

## 7. Recommended First Step

Before touching code: create tag/baseline `v1.0-core` (current build is already green),
then enable `raf_com` **only after** CMakeLists + headers + types are consistent.
Use feature flags (`Kconfig.projbuild`) so new modules default to OFF.
