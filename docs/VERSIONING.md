# Versioning, Compatibility & Config Lifecycle

This document defines release rules, API compatibility guarantees, and the configuration lifecycle design for long-term development.

---

## 1. Semver Policy (Semantic Versioning)

RAF Framework follows the `MAJOR.MINOR.PATCH` format:

- **v1.x Stability Guarantee**: public (`STABLE`) APIs in v1.0 are kept compatible for at least **2 years**.
- **PATCH (`1.0.x`)**: internal bug fixes and documentation updates. **No** changes to public API signatures or public structs.
- **MINOR (`1.1.0`, `1.2.0`)**: addition of new functions/modules and new fields appended to the end of `EXTENDED` structs. Never removes existing APIs.
- **MAJOR (`2.0.0`)**: may modify or remove old APIs after a deprecation period.

### Deprecation & Struct Compatibility Rules
1. Functions slated for removal must be marked `__attribute__((deprecated("replacement message")))` for at least **1 MINOR release** before removal in the next MAJOR release.
2. In `EXTENDED` structs (e.g., `raf_com_status_t`, `raf_com_health_t`, `raf_com_cfg_t`), new fields may only be **appended at the end of the struct**. Never access fields by raw offset/index.
3. **Release tags are permanent (immutable)**: tags such as `v1.0-core` or `v1.0-fase3-hw-verified` must never be moved or force-updated. New fixes always receive a new commit and a new tag.

---

## 2. API Stability Levels (Trust Boundaries)

Every declaration in public headers carries a `STABILITY` comment:

| Level | Promise | Examples |
|---|---|---|
| **STABLE** | Stable across v1.x. Breaking changes only in v2.0. | `raf_init()`, `raf_start()`, `raf_task_register()`, `raf_app_register_modules()`, `raf_com_publish()`, `raf_com_cmd_register()` |
| **EXTENDED** | Fields/options may be added in v1.x minor releases with a migration guide. | `raf_com_status_t`, `raf_com_health_t`, `raf_task_stats_t` |
| **INTERNAL** | Implementation details; may change at any time without notice. | Internal helpers, `raf_com_netmgr_status_t` details, internal states |

---

## 3. Config Lifecycle Design (v1.1 Target)

In v1.0, all configuration is *compile-time* in `main/app_config.h` and passed to `raf_com_init()` at boot. For field requirements in v1.1 (changing thresholds/periods without reflashing), a 3-layer architecture is planned:

```
1. Compile-time default (main/app_config.h)
          |
          v  (overridden if present in NVS and valid)
2. NVS persisted value (namespace "raf_cfg")
          |
          v  (overridden at runtime via MQTT / Console / HTTP)
3. Runtime override (volatile in RAM, or saved to NVS)
```

### Conventions & Migration Rules for v1.1
- **NVS Key Convention**: `raf_cfg_<module>_<param>` (max 15 characters for ESP-IDF NVS keys, e.g., `hlth_per_ms`, `imu_alert_g`, `buf_ttl_ms`).
- **Planned Abstraction API**:
  - `esp_err_t raf_config_get_int(const char *key, int32_t def_val, int32_t *out);`
  - `esp_err_t raf_config_set_int(const char *key, int32_t val, bool persist);`
  - `esp_err_t raf_config_reset(void);`
- **Mandatory Validation**: if an NVS value is outside the safe range or corrupted, the getter **must fall back** to the compile-time default and log a warning, never using garbage values.
- **Note for New Modules Starting Now**: avoid scattering `#define` directly into task logic; store working parameters in the module's state struct so they can easily be wired to `raf_config_get_*` or runtime commands later.
