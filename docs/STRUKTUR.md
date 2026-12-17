# Struktur & API RAF Framework

Dokumen ini menjelaskan isi `C:\Project_ESP` apa adanya (setelah perbaikan v1.0),
supaya anggota tim bisa langsung memakai tanpa membaca seluruh source.

---

## 1. Peta Modul & Arsitektur 4-Layer

```
Layer 4 (Application / Domain Logic):
  main/ (bsp_board.h + app_config.h + user_app.c [opt-in layanan + CONTOH Relay/IMU/LCD] + main.c)
   └── raf_app (raf_app_runner.c + raf_services.c: boot engine generik, opt-in facade, app state machine)

Layer 3 (Middleware / Service / RTOS):
  raf_core     -> scheduler, statistik jitter/deadline, TWDT
  raf_utils    -> multi-instance ring buffer (raf_rb_t), CRC, Kalman 1D
  raf_logger   -> data logger non-blocking (raf_rb_t) + rotasi file + read/write Flash/SD
  raf_ble      -> Bluetooth BLE (NimBLE NUS) + TX ring buffer non-blocking
  raf_ota      -> OTA firmware update non-blocking + rollback protection
  raf_com      -> event bus, WiFi, netmgr, offline buffer, cmd, MQTT, health, link router (UART/CAN)

Layer 2 (BSP & Device Drivers - Handle Struct):
  main/bsp_board.h -> pemetaan pinout & alamat board (WROOM / WROVER + SD SPI)
  raf_modules      -> driver contoh independen (raf_relay_t, raf_imu_t, raf_lcd_t) siap hapus/ganti

Layer 1 (Hardware / MCU & HAL):
  raf_hal          -> abstraksi GPIO+ISR, shared I2C, UART, CAN(TWAI), Storage(SPIFFS/SD), BLE, OTA, sys
```

- **`main/` (Zona User)** berisi `bsp_board.h` (pinout fisik board), `app_config.h` (konfigurasi aplikasi & switch fitur, tersedia template `app_config.example.h`), `user_app.c` (logika proyek & `[CONTOH]` Relay/IMU/LCD yang bebas dihapus/diganti), serta `main.c` (`user_app_start()`).
- **`components/raf_hal/`** mengisolasi seluruh driver peripheral ESP-IDF (`driver/gpio.h`, `driver/i2c_master.h`, `driver/uart.h`, `esp_twai.h`, `esp_timer.h`, `esp_system.h`).
- **`components/raf_modules/`** berisi driver perangkat berbasis *handle struct* (`*_configure`, `*_init`, `*_read`/`*_set`) dengan `file(GLOB)` dan `#if __has_include`, tanpa dependensi ke `raf_com` maupun `driver/*`.
- **`components/raf_app/src/raf_app_runner.c`** adalah **boot engine generik** yang tidak mengetahui detail sensor/aktuator tertentu, dan hanya menjalankan:
  1. Komunikasi (`raf_com_init` / `raf_com_start` bila `APP_ENABLE_COM = 1`).
  2. Dispatcher GPIO interrupt aman-RTOS (`raf_app_isr_init` lewat `raf_hal`).
  3. Scheduler & **TWDT** (`raf_init` / `raf_start`) untuk tabel modul user dari `main/user_app.c`.

---

## 2. `raf_core`

### 2.1 `raf_config.h` — konfigurasi compile-time

Semua nilai memakai pola `#ifndef` sehingga bisa di-override lewat build flag atau
`target_compile_definitions()`.

| Makro | Default | Keterangan |
|---|---:|---|
| `RAF_CONFIG_MAX_TASKS` | 32 | Maksimum task (valid 1..64) |
| `RAF_CONFIG_TASK_NAME_MAX_LEN` | 16 | Termasuk NUL (valid 8..64) |
| `RAF_CONFIG_DEFAULT_STACK_SIZE` | 3072 | Stack bila `stack_size == 0` (valid 2048..16384) |
| `RAF_CONFIG_WDT_ENABLED` | 1 | Aktifkan TWDT |
| `RAF_CONFIG_WDT_TIMEOUT_MS` | 12000 | Timeout awal |
| `RAF_CONFIG_WDT_AUTO_EXPAND` | 1 | Perpanjang otomatis |
| `RAF_CONFIG_WDT_GRACE_MARGIN_MS` | 3000 | Margin auto-expand |
| `RAF_CONFIG_WDT_TRIGGER_PANIC` | 1 | Timeout WDT -> panic/reboot |
| `RAF_CONFIG_WDT_IDLE_CORE_MASK` | 0 | Bitmask core yang idle task-nya ikut diawasi |

Nilai di luar range menghasilkan `#error` saat kompilasi.

### 2.2 State lifecycle

```
UNINITIALIZED --raf_init()--> INITIALIZED --register--> REGISTERING --raf_start()--> RUNNING
                                                                         |
                                                                    raf_stop()
                                                                         v
                                                                    STOPPED --raf_init()--> INITIALIZED ...
```

`ERROR`: terjadi bila mutex gagal dibuat, WDT gagal dikonfigurasi, atau pembuatan
task gagal di tengah `raf_start()`. Dari `ERROR` tidak bisa lanjut tanpa reset.

### 2.3 `raf_task_config_t`

| Field | Wajib | Default | Catatan |
|---|---|---|---|
| `name` | ya | — | maks 15 karakter efektif |
| `period_ms` | ya | — | harus >= 1 tick (10 ms pada HZ=100) |
| `phase_ms` | tidak | 0 | delay awal, untuk stagger boot |
| `deadline_ms` | tidak | 0 | 0 = tidak dicek; harus <= `period_ms` |
| `priority` | tidak | 0 -> dipaksa valid | 1..5 |
| `core` | tidak | 0 (`RAF_CORE_0`) | pakai `RAF_CORE_ANY` untuk tidak di-pin |
| `stack_size` | tidak | 0 (-> 3072) | 0 atau >= 2048 |
| `callback` | ya | — | dipanggil tiap perioda |
| `arg` | tidak | NULL | diteruskan ke callback |
| `enabled_on_boot` | tidak | false | false = task dibuat tapi callback dilewati |

Catatan penting: nilai 0 pada `priority` dan `core` **bukan** "default otomatis".
`priority = 0` ditolak validasi; `core = 0` berarti task di-pin ke core 0.
Selalu isi eksplisit (`RAF_PRIO_MID`, `RAF_CORE_ANY`, dst.).

### 2.4 Statistik (`raf_task_stats_t`)

| Field | Arti |
|---|---|
| `execution_count` | jumlah callback dieksekusi |
| `execution_overruns` | jumlah eksekusi yang durasinya > `deadline_ms` |
| `deadline_misses` | jumlah eksekusi yang selesai setelah `expected + deadline_ms` |
| `missed_periods` | jumlah perioda yang terlewat (wake-up tertunda >= 1 perioda) |
| `min/max/avg/last_exec_us` | durasi callback (mikrodetik) |
| `max_jitter_us` | selisih absolut waktu mulai aktual vs jadwal |
| `stack_high_water` | sisa stack minimum dalam **byte** (di ESP-IDF `StackType_t` = `uint8_t`) |

Saat `missed_periods` terdeteksi, jadwal di-resync (tidak mengejar ketinggalan
dengan burst eksekusi).

### 2.5 Perilaku task wrapper

1. Delay `phase_ms` (sekali).
2. Daftar ke TWDT (`esp_task_wdt_add`).
3. Loop:
   - baca `enabled`, `period_ms`, `deadline_ms` di bawah mutex slot
   - transisi enable/disable -> reset jadwal & `expected_us`
   - bila enabled: ukur durasi callback, hitung jitter/overrun/deadline miss
   - reset TWDT
   - tunggu sampai tick jadwal berikutnya (dipecah chunk 100 ms agar `raf_stop()`
     responsif)
   - deteksi perioda terlewat, resync bila perlu
4. Saat `raf_stop()` diminta: keluar dari loop, `esp_task_wdt_delete(NULL)`,
   set `handle = NULL`, `vTaskDelete(NULL)`.

### 2.6 API

```c
/* Lifecycle */
esp_err_t raf_init(void);
esp_err_t raf_task_register(const raf_task_config_t *cfg, raf_task_id_t *out_id);
esp_err_t raf_start(void);
esp_err_t raf_stop(void);
raf_scheduler_state_t raf_get_state(void);

/* Lookup */
size_t    raf_get_task_count(void);
esp_err_t raf_get_task_id_by_name(const char *name, raf_task_id_t *out_id);

/* Kontrol runtime */
esp_err_t raf_task_enable(raf_task_id_t id);
esp_err_t raf_task_disable(raf_task_id_t id);
esp_err_t raf_task_enable_by_name(const char *name);
esp_err_t raf_task_disable_by_name(const char *name);
esp_err_t raf_task_set_period(raf_task_id_t id, uint32_t period_ms);
esp_err_t raf_task_get_config(raf_task_id_t id, raf_task_config_t *out_cfg);

/* Statistik */
esp_err_t raf_task_get_stats(raf_task_id_t id, raf_task_stats_t *out);
esp_err_t raf_task_get_stats_by_name(const char *name, raf_task_stats_t *out);
esp_err_t raf_reset_metrics(raf_task_id_t id);
esp_err_t raf_reset_all_metrics(void);
void      raf_print_stats(void);
```

`raf_stop()`:
- hanya valid saat `RUNNING`; mengembalikan `ESP_ERR_INVALID_STATE` bila dipanggil
  dari dalam callback task framework (tidak boleh bunuh diri).
- menunggu semua task keluar, timeout `max_period + 1000 ms`.
- bila sukses: semua slot dibersihkan, mutex dihapus, state `STOPPED`,
  `raf_init()` boleh dipanggil lagi.
- bila timeout: `ESP_ERR_TIMEOUT`, state tetap `RUNNING` (callback yang terlalu
  lama menahan task).

---

## 3. `raf_app`

```c
typedef struct {
    const char        *name;
    esp_err_t        (*init)(void);   /* opsional */
    raf_task_config_t  task;          /* task.callback == NULL -> tidak didaftarkan */
    bool               required;
} raf_module_t;

esp_err_t raf_app_register_modules(const raf_module_t *modules, size_t count);
esp_err_t raf_app_register_modules_ex(const raf_module_t *modules, size_t count,
                                      raf_task_id_t *ids_out, size_t ids_capacity,
                                      size_t *registered_out);
```

Alur per modul:
1. `init` dipanggil bila tidak NULL.
   - gagal + `required` -> seluruh proses berhenti, error dikembalikan.
   - gagal + opsional -> modul dilewati (task-nya tidak didaftarkan).
2. `task.callback != NULL` -> `raf_task_register()`. `task.name` wajib terisi.
3. Modul boleh init-only (callback NULL) atau task-only (init NULL).

`_ex` mengembalikan task ID per modul (urutan sama dengan array), sehingga aplikasi
tidak perlu mencari ID lewat nama. Slot yang tidak mendapat task diisi
`RAF_TASK_INVALID_ID`.

---

## 4. `raf_utils`

### 4.1 Ring buffer (`raf_ringbuf.h`)

Satu instance global, `RINGBUF_TYPE_NOSPLIT`, default 2048 byte.

```c
esp_err_t raf_ringbuf_init(size_t size);       // 0 = default; idempotent
void      raf_ringbuf_deinit(void);            // reset statistik
bool      raf_ringbuf_is_ready(void);

bool      raf_ringbuf_send(const void *data, size_t len, uint32_t wait_ms);
bool      raf_ringbuf_send_from_isr(const void *data, size_t len,
                                    BaseType_t *px_high_prio_woken);
void     *raf_ringbuf_receive(size_t *item_size, uint32_t wait_ms);
void      raf_ringbuf_free(void *item);        // WAJIB setelah receive

raf_ringbuf_stats_t raf_ringbuf_get_stats(void);
void      raf_ringbuf_reset_stats(void);
void      raf_ringbuf_print_stats(void);
```

Aturan kepemilikan & thread-safety:
- `init`/`deinit` **bukan** thread-safe: panggil dari satu tempat (idealnya init modul
  sebelum `raf_start()`), jangan dari dua task.
- `send` / `send_from_isr` / `receive` aman dipanggil dari banyak task (dijamin
  implementasi FreeRTOS ring buffer).
- Item hasil `receive` adalah pointer ke memori internal ring buffer; **wajib**
  dikembalikan dengan `raf_ringbuf_free()`. Lupa free = buffer cepat penuh.
- Statistik `total_sent/total_received/dropped_packets` memakai atomic builtin.

Struktur paket biner: `raf_packet_t` (packed) — preamble `0xAA`, `msg_type`,
`payload_len`, `payload[64]`, `crc16`.

### 4.2 CRC

```c
uint16_t raf_crc16(const void *data, size_t len);          // esp_rom_crc16_le
uint32_t raf_crc32(const void *data, size_t len);          // esp_rom_crc32_le
bool     raf_verify_crc16(const void *data, size_t len, uint16_t expected);
bool     raf_verify_crc32(const void *data, size_t len, uint32_t expected);
```

### 4.3 Kalman 1D

```c
void  raf_kalman1d_init(raf_kalman1d_t *kf, float Q, float R, float x0);
void  raf_kalman1d_reset(raf_kalman1d_t *kf);
float raf_kalman1d_update(raf_kalman1d_t *kf, float measurement);
```

- `Q` = process noise, `R` = measurement noise. `R` dipaksa minimal `1e-6` agar tidak
  terjadi pembagian nol.
- `reset()` mengembalikan `initialized = false` dan `P = 1`; nilai `x` dipertahankan.
- Pembaruan: `P += Q`, `K = P/(P+R)`, `x += K*(z-x)`, `P = (1-K)*P`.

---

## 5. `raf_com` — status

**Aktif dan dibuild** sejak Fase 1. Event bus Fase 2a, WiFi Fase 2b, netmgr
Fase 2c, offline buffer Fase 3b, command dispatcher Fase 3c (13 Des 2026).
Kode lama dipindah ke `legacy/raf_com_legacy/` dan tidak ikut dibuild.

Isi saat ini:

```
components/raf_com/
├── CMakeLists.txt               # SRCS eksplisit (bukan SRC_DIRS)
├── include/
│   ├── raf_com.h                # umbrella
│   ├── raf_com_types.h          # state/cfg/status + kontrak state
│   ├── raf_com_event.h          # event bus + aturan subscriber B1
│   ├── raf_com_wifi.h           # WiFi STA (hanya publisher event)
│   ├── raf_com_netmgr.h         # pemilik tunggal state koneksi
│   ├── raf_com_buffer.h         # offline buffer + sink transport
│   ├── raf_com_cmd.h            # command dispatcher + subscribe fn
│   ├── raf_com_mqtt.h           # MQTT transport (sink buffer, subscribe cmd)
│   ├── raf_com_health.h         # health beacon (snapshot JSON tiap N ms)
│   ├── raf_com_uart.h           # non-blocking UART via raf_hal_uart
│   ├── raf_com_can.h            # non-blocking CAN (TWAI) via raf_hal_can
│   └── raf_com_link.h           # router link UART <-> CAN (C01/C02 + TX ringbuf)
└── src/
    ├── raf_com.c                # lifecycle + validasi + status + raf_com_publish
    ├── raf_com_event.c          # queue 64, task dispatcher, recent 256
    ├── raf_com_wifi.c           # NVS/netif/event loop/driver WiFi
    ├── raf_com_netmgr.c         # task state machine + backoff
    ├── raf_com_buffer.c         # queue entri tetap + task flush
    ├── raf_com_cmd.c            # queue perintah + task dispatcher
    ├── raf_com_mqtt.c           # esp_mqtt client, LWT, event -> buffer/cmd
    ├── raf_com_health.c         # task snapshot JSON
    ├── raf_com_uart.c           # task RX UART
    ├── raf_com_can.c            # task RX CAN (segmentasi TX 8 byte)
    └── raf_com_link.c           # TX ringbuf raf_rb_t + auto-fallback UART/CAN
```

Yang sudah berfungsi:

- `raf_com_init(&cfg)` - validasi, simpan config, event bus, driver WiFi
  (belum connect), subscriber netmgr, queue buffer, tabel command, UART, CAN, dan link router.
  Config invalid -> `INVALID_ARG`, state tetap `UNINITIALIZED`.
- `raf_com_start()` - event bus -> buffer -> cmd -> WiFi `esp_wifi_start()` ->
  netmgr -> MQTT client -> health -> UART -> CAN -> link router.
- `raf_com_stop()` - link -> CAN -> UART -> netmgr -> WiFi -> MQTT -> cmd -> buffer -> health -> event bus -> lepas resource; `STOPPED` (terminal), independen dari `raf_stop()`.
- `raf_com_link_send()` / `raf_com_link_select()` - kirim non-blocking via `raf_rb_t`, perintah `C01` (UART) / `C02` (CAN Bus), serta auto-fallback ke UART jika CAN tidak terdeteksi / `BUS_OFF`.
- `raf_com_get_state()` / `raf_com_get_status()` — snapshot aman;
  `wifi_connected` dari status driver, `buffer_count` dari isi queue.
- `raf_com_get_config()` — `const` pointer; `raf_com_get_config_copy()`.
- `raf_com_event_publish()` / `_isr()` — non-blocking, hanya saat bus RUNNING.
- `raf_com_event_subscribe()` — hanya sebelum `raf_com_start()`.
- `raf_com_buffer_*` — push non-blocking, overflow buang item tertua, TTL,
  sink dipanggil dari task `raf_buf`.
- `raf_com_cmd_*` — register sebelum start, `queue_push` dari handler MQTT,
  handler dipanggil dari task `raf_cmd`, subscribe ulang saat
  `MQTT_CONNECTED`.
- `raf_com_mqtt_*` — client MQTT (LWT dari config), sink buffer via
  `raf_com_mqtt_publish_now()`, subscribe fn cmd via `raf_com_mqtt_subscribe()`,
  `MQTT_EVENT_DATA` dipush ke queue cmd, event bus `RAF_EV_MQTT_CONNECTED`/
  `RAF_EV_MQTT_DISCONNECTED`.
- `raf_com_publish(topic, data, qos)` — publish ke MQTT; kalau MQTT belum
  terhubung, item masuk offline buffer (fallback).
- `raf_com_health_*` — task `raf_health` mempublikasikan JSON snapshot
  (uptime, heap, RSSI, koneksi WiFi/MQTT, count buffer/command, last_error)
  ke topik dari config `raf_com_cfg_t.health`; warning heap rendah memicu
  event `RAF_EV_HEALTH_WARN`.
- `raf_com_event_recent()` / `_dump_recent()` / `_get_stats()` — diagnosa.
- `raf_com_wifi_get_status()` — `connected`, `rssi`, jumlah connect/disconnect,
  reason terakhir.
- `raf_com_netmgr_is_online()` / `raf_com_netmgr_get_status()` — state
  `IDLE/CONNECTING/ONLINE/BACKOFF`, retry, backoff.

Pembagian tugas yang mengikat:

| Modul | Boleh | Tidak boleh |
|---|---|---|
| `raf_com_wifi.c` | publish `WIFI_STARTED/UP/DOWN`, baca status | memanggil `esp_wifi_connect()`, menghitung retry |
| `raf_com_netmgr.c` | memanggil `esp_wifi_connect()`, atur backoff, publish `NET_UP/DOWN` | I/O jaringan lain, parsing |
| `raf_com_mqtt.c` | `raf_com_mqtt_publish_now()` (sink buffer), `raf_com_mqtt_subscribe()` (subscribe cmd), LWT, push `MQTT_EVENT_DATA` ke queue cmd | memanggil `esp_wifi_connect()`, menghitung retry, parsing payload |
| subscriber event bus | set bit / kirim queue timeout 0 | blocking, log berat, I/O |

Kontrak penting: **semua publish/subscribe gagal dengan
`ESP_ERR_INVALID_STATE` bila state bukan `RUNNING`.** Aturan subscriber
(non-blocking, < 100 µs) ada di `raf_com_event.h` dan `docs/RTOS_RULES.md` (E1-E7).

Semua fitur komunikasi inti (Fase 1-3d + UART/CAN link router) sudah aktif. HTTP diagnostic disiapkan untuk pengembangan lanjutan.

Catatan QEMU: emulator tidak punya PHY WiFi/BT, jadi set `APP_ENABLE_WIFI 0` dan nonaktifkan BLE saat `idf.py qemu`. Flash ke board: kembalikan ke `1`.

Rencana lengkap: `docs/RENCANA_RAF_COM.md`.
Aturan RTOS yang mengikat: `docs/RTOS_RULES.md`.
Yang belum diuji di hardware: `docs/FASE1_KENDALA.md`.

---

## 6. `raf_hal` (Layer 1 — Hardware Abstraction Layer)

Mengisolasi seluruh API hardware ESP-IDF di `components/raf_hal/`. Header di `components/raf_hal/include/` tidak pernah meng-include `driver/*`, `freertos/*`, `nimble/*`, `esp_https_ota.h`, atau `esp_vfs_fat.h`.

| Header | Fungsi Utama |
|---|---|
| `raf_hal_gpio.h` | `raf_hal_gpio_config/write/read` + ISR dispatcher (`raf_hal_gpio_isr_init/attach/detach`) |
| `raf_hal_i2c.h` | Shared I2C master bus pool (`RAF_HAL_I2C_PORT_0/1` ber-refcount) + `raf_hal_i2c_dev_init/deinit/write/write_read` |
| `raf_hal_uart.h` | `raf_hal_uart_init/deinit/read/write/available` |
| `raf_hal_can.h` | ESP-IDF 6.0 TWAI (`esp_twai.h`), ISR RX queue (`raf_hal_can_init/deinit/receive/transmit/is_bus_ok`) |
| `raf_hal_storage.h` | Storage modular: `RAF_STORAGE_FLASH` (SPIFFS `/storage`), `RAF_STORAGE_SD_SPI` (FATFS `/sdcard`), `RAF_STORAGE_AUTO` |
| `raf_hal_ble.h` | NimBLE GATT Nordic UART Service (`raf_hal_ble_init/deinit/notify/is_connected/is_notify_enabled`) |
| `raf_hal_ota.h` | `raf_hal_ota_confirm_running_app`, `raf_hal_ota_perform`, `raf_hal_ota_get_running_partition` |
| `raf_hal_sys.h` | `raf_hal_time_us`, `raf_hal_delay_us/ms`, `raf_hal_free_heap_bytes`, `raf_hal_reboot` |

Catatan BLE Flash: jika `CONFIG_BT_ENABLED` dimatikan di `sdkconfig`, `raf_hal_ble.c` mengompilasi stub ringan yang mengembalikan `ESP_ERR_NOT_SUPPORTED`.

---

## 7. `raf_modules` (Layer 2 — Handle-Struct Device Drivers)

Seluruh driver di `components/raf_modules/` memakai pola **handle struct** dan **tidak boleh** meng-include `driver/*` maupun `raf_com.h`:

* `raf_mod_relay.h` (`raf_relay_t`): `raf_relay_configure/init/deinit/set/toggle/read/get_status/is_healthy`
* `raf_mod_imu.h` (`raf_imu_t`): `raf_imu_configure/init/deinit/read/get_last/is_healthy` (MPU6050 + Kalman 1D)
* `raf_mod_lcd.h` (`raf_lcd_t`): `raf_lcd_configure/init/deinit/load_custom_char/write_line/clear/is_healthy` (HD44780/PCF8574)

`raf_modules.h` memakai `#if __has_include(...)` dan mendefinisikan `RAF_HAS_MOD_RELAY`, `RAF_HAS_MOD_IMU`, `RAF_HAS_MOD_LCD`, sehingga menghapus modul tertentu tidak menimbulkan error kompilasi.

---

## 8. `raf_logger`, `raf_ble`, `raf_ota` (Layer 3 — Layanan Modular)

* **`raf_logger`** (`components/raf_logger/include/raf_logger.h`):
  * `raf_logger_init/start/stop/deinit`, `raf_logger_write(tag, line)` (non-blocking via `raf_rb_t`), `raf_logger_read_lines(max_lines, cb, ctx, &count)` (mutex-protected), `raf_logger_clear()`, `raf_logger_get_stats()`, `raf_logger_is_healthy()`.
  * Rotasi otomatis `<filename>` -> `<filename>.bak` saat mencapai `max_file_bytes`.
* **`raf_ble`** (`components/raf_ble/include/raf_ble.h`):
  * `raf_ble_init/start/stop/deinit`, `raf_ble_set_rx_cb()`, `raf_ble_send(str)` (non-blocking via `raf_rb_t`), `raf_ble_is_connected()`, `raf_ble_is_healthy()`, `raf_ble_get_stats()`.
* **`raf_ota`** (`components/raf_ota/include/raf_ota.h`):
  * `raf_ota_init/deinit`, `raf_ota_start(url_override)` (non-blocking background task), `raf_ota_get_status()`, `raf_ota_state_name()`, `raf_ota_is_busy()`.
  * Konfirmasi rollback otomatis pada `raf_ota_init()` ketika `auto_confirm_on_boot = true`.

---

## 9. `raf_services` & Alur Boot Modern (`main/main.c` -> `main/user_app.c`)

`main/main.c` mengisi `raf_com_cfg_t` dari `main/app_config.h` (yang meng-include `main/bsp_board.h`) lalu memanggil `user_app_start(&s_com_cfg)` di `main/user_app.c`:

```c
raf_services_reset();

/* Uncomment (atau comment //) layanan yang diinginkan di main/user_app.c */
(void)raf_service_wired_enable(&com_cfg, on_link_rx_line, NULL);
(void)raf_service_wifi_mqtt_enable(&com_cfg);
(void)raf_service_logger_enable(&logger_cfg);
(void)raf_service_ble_enable(&ble_cfg, on_ble_rx_line, NULL);
(void)raf_service_ota_enable(&ota_cfg);

return raf_services_boot(s_user_modules,
                         sizeof(s_user_modules) / sizeof(s_user_modules[0]));
```

`raf_services_boot()` menyalakan layanan opt-in yang dipilih lalu memanggil `raf_app_boot(&app_cfg)` (menyalakan `raf_com`, `raf_app_isr_init()`, `raf_init()`, mendaftarkan `s_user_modules[]`, `raf_start()`, dan `raf_com_start()`). State mesin aplikasi dapat dipantau/diubah lewat `raf_app_set_state()` dan `raf_app_get_state()` (`BOOT`, `NORMAL`, `ALARM`, `DEGRADED`).
