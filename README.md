# RAF Framework

Framework aplikasi untuk **ESP32** berbasis ESP-IDF. Tujuannya sederhana: rekan satu tim
tidak perlu lagi membuat FreeRTOS task, mengatur perioda, menghitung jitter, atau memasang
watchdog dari nol. Cukup tulis `init` + `callback`, daftarkan sebagai modul, selesai.

```
raf_init()  ->  raf_app_register_modules()  ->  raf_start()
                        |
                        +-- satu modul = satu task periodik (period, phase, deadline,
                            priority, core, stack, statistik, enable/disable runtime)
```

## 5-Minute Quickstart (Target Onboarding: < 15 Menit)

1. **Clone / buka workspace** `C:\Project_ESP`.
2. **Edit kredensial WiFi & Device ID** di `main/app_config.h`:
   ```c
   #define APP_DEVICE_ID      "esp32-dev-01-a1b2"
   #define APP_WIFI_SSID      "NamaWiFiAnda"
   #define APP_WIFI_PASSWORD  "PasswordWiFiAnda"
   ```
3. **Build & Flash**:
   ```powershell
   .\build.ps1 -p COMx flash monitor
   ```
4. **Lihat data masuk di MQTT**:
   ```powershell
   & "C:\Program Files\Mosquitto\mosquitto_sub.exe" -h broker.emqx.io -p 1883 -u emqx -P public -t "device/esp32-dev-01-a1b2/#" -v
   ```
   Template modul paling ringkas: `examples/hello_module.c`.

### Dokumen Kontrak & Operasional

| Dokumen | Isi |
|---|---|
| `docs/GUARANTEES.md` | Budget durasi task, latency event bus (< 100 us), boot time, worst-case |
| `docs/FAILURE_MODES.md` | Katalog error (Recoverable/Degraded/Fatal) & tabel troubleshooting |
| `docs/VERSIONING.md` | Kebijakan Semver, stability tier (`STABLE`/`EXTENDED`), desain NVS v1.1 |
| `docs/TESTING.md` | Cara uji tanpa hardware (QEMU/mock) & verifikasi heap/stack |
| `docs/RTOS_RULES.md` | Aturan RTOS (R1-R12), event bus (E1-E7), dan hardware |

## Fitur

| Fitur | Keterangan |
|---|---|
| Scheduler periodik | Satu FreeRTOS task per modul, `period_ms` + `phase_ms` (stagger boot) |
| Statistik per task | jumlah eksekusi, min/max/avg durasi, jitter, overrun, deadline miss, missed period, sisa stack |
| Kontrol runtime | enable/disable per task (by ID atau by name), ubah perioda saat berjalan |
| Watchdog | TWDT dikonfigurasi otomatis, timeout menyesuaikan perioda terpanjang (auto-expand) |
| Registry modul | `raf_module_t` generik: init opsional, task opsional, `required` flag |
| Utils | ring buffer (NOSPLIT, single global instance), CRC16/CRC32, Kalman filter 1D |
| Lifecycle | `init -> register -> start -> stop -> init` (bisa diulang) |

## Kebutuhan

- ESP-IDF **>= 5.0** (project ini dibangun & diuji dengan **v6.0**, target `esp32`)
- Flash minimal 2 MB (default project: 2 MB, partition `single app`)
- `CONFIG_FREERTOS_HZ = 100` -> **1 tick = 10 ms**, jadi perioda efektif minimum 10 ms

## Struktur Project

```
.
├── CMakeLists.txt              # whitelist component (main, raf_core, raf_app, raf_utils, raf_hal, raf_logger, raf_ble, raf_ota, raf_com, raf_modules)
├── partitions.csv              # partisi 4MB: ota_0 (1.5MB), ota_1 (1.5MB), storage SPIFFS (896KB)
├── sdkconfig                   # konfigurasi ESP-IDF (4MB, NimBLE BLE, HTTP OTA + rollback)
├── main/                       # === ZONA USER (cukup edit folder ini) ===
│   ├── bsp_board.h             # pemetaan pinout & alamat board (WROOM / WROVER + SD SPI)
│   ├── app_config.h            # ★ SATU-SATUNYA konfigurasi aplikasi (WiFi, MQTT, BLE, OTA, Logger)
│   ├── app_config.example.h    # template aman untuk GitHub (tanpa kredensial asli)
│   ├── user_app.c / .h         # ★ LOGIKA USER, opt-in layanan (//), & [CONTOH] Relay, IMU, LCD
│   ├── main.c                  # boot wrapper tipis -> panggil user_app_start()
│   └── CMakeLists.txt
├── components/                 # === ZONA FRAMEWORK (tidak perlu diedit user) ===
│   ├── raf_hal/                # Layer 1 HAL: GPIO+ISR, shared I2C, UART, CAN(TWAI), Storage, BLE, OTA, sys
│   ├── raf_modules/            # Layer 2 Driver contoh handle-struct (relay, imu, lcd) - bebas hapus
│   ├── raf_core/               # Layer 3 RTOS: scheduler + TWDT + statistik
│   ├── raf_utils/              # Layer 3 Utils: multi-instance ring buffer (raf_rb_t), CRC, Kalman 1D
│   ├── raf_logger/             # Layer 3 Data Logger: ringbuf non-blocking + rotasi + read/write Flash/SD
│   ├── raf_ble/                # Layer 3 Bluetooth BLE (NimBLE NUS) + TX ringbuf
│   ├── raf_ota/                # Layer 3 OTA Firmware Update + rollback confirmation
│   ├── raf_com/                # Layer 3 Com: event bus, WiFi, netmgr, buffer, cmd, MQTT, health, link (UART/CAN)
│   └── raf_app/                # Engine boot generik + opt-in facade (raf_services) + app state machine
├── legacy/
│   └── raf_com_legacy/         # kode raf_com lama, TIDAK dibuild (referensi saja)
├── examples/
│   ├── hello_module.c          # template modul minimal (< 5 menit)
│   └── test_skeleton.c         # template unit-test modul user
└── docs/
    ├── GUARANTEES.md           # budget eksekusi, latency, boot time, worst-case
    ├── FAILURE_MODES.md        # katalog error & matriks troubleshooting
    ├── VERSIONING.md           # Semver, stability tier, desain config NVS v1.1
    ├── TESTING.md              # panduan uji tanpa hardware (QEMU/mock) & memori
    ├── STRUKTUR.md             # detail arsitektur & API
    ├── RTOS_RULES.md           # R1-R12 + event bus E1-E7 + hardware
    └── FASE1_KENDALA.md        # checklist verifikasi hardware
```

## Build & Flash

```powershell
# Cara yang disarankan (wrapper): export IDF + pilih Git yang benar otomatis
cd C:\Project_ESP
.\build.ps1 build
.\build.ps1 -p COMx flash monitor
```

Wrapper melakukan dua hal: meng-export ESP-IDF bila belum, dan menaruh
**Git for Windows lengkap** di depan `PATH`. Di mesin ini ada git scoop minimal
yang tidak punya `git submodule`, sehingga tanpa wrapper IDF mencetak:

```
git: 'submodule' is not a git command
```

Pesan itu tidak menggagalkan build, tapi bisa dihilangkan permanen dengan
`.\build.ps1` (atau `setx IDF_SKIP_CHECK_SUBMODULES 1` sekali, lalu buka
terminal baru). Build incremental dengan `idf.py build` biasa tetap bersih.

### QEMU (opsional)

QEMU tidak mengemulasikan PHY WiFi: `esp_wifi_start()` akan berhenti di
`assert failed: esp_phy_enable`. Untuk uji boot di emulator, set
`APP_ENABLE_WIFI 0` di `app_config.h`, lalu kembalikan ke `1` sebelum flash.

### Verifikasi MQTT (broker publik EMQX)

Broker publik `broker.emqx.io:1883` memerlukan kredensial default EMQX untuk
subscribe yang andal (`-u emqx -P public`). Tanpa kredensial, `mosquitto_sub`
bisa mendapat "All subscription requests were denied".

```powershell
& "C:\Program Files\Mosquitto\mosquitto_sub.exe" -h broker.emqx.io -p 1883 -u emqx -P public -t "device/<id>/#" -v
```

Ganti `<id>` dengan `APP_DEVICE_ID` (saat ini `esp32-dev-01-a1b2`).

### Aturan file sumber (penting)

- **ASCII murni.** Jangan tulis `—`, `★`, `Ω`, `µ`, `→` di `.c/.h`. Karakter
  non-ASCII membuat `idf.py` crash di console Windows cp1252 saat mencetak
  baris error compiler (`UnicodeEncodeError`).
- **Jangan pakai fitur editor "convert to uppercase".** Preprocessor C
  case-sensitive: `#DEFINE`, `#IF`, `0X27`, `2.5F` semuanya invalid.
- `main/app_config.h` adalah satu-satunya tempat konfigurasi aplikasi.

## Konfigurasi — Satu File

Konfigurasi perangkat (pin, perioda, threshold, dan credential) ada di
**`main/app_config.h`**. Nilai Wi-Fi di repository adalah placeholder; ganti
secara lokal untuk perangkat Anda dan jangan commit credential yang sebenarnya.
Periksa `git diff` sebelum push untuk memastikan tidak ada credential yang ikut.

```c
// main/app_config.h
#define APP_WIFI_SSID   "NamaAP_Pabrik"
#define PIN_RELAY       4
#define RELAY_ACTIVE_LEVEL 1
```

`main.c` membaca file itu dan mengisi `raf_com_cfg_t`. Component `raf_com`
**tidak pernah** meng-include `app_config.h`, jadi framework tetap generic dan
bisa dipakai project lain.

Urutan boot yang benar:

```c
ESP_ERROR_CHECK(raf_com_init(&s_com_cfg));   // validasi config
ESP_ERROR_CHECK(raf_init());                 // scheduler + WDT
ESP_ERROR_CHECK(raf_app_register_modules(...));
ESP_ERROR_CHECK(raf_start());
```

## Alur Kerja Developer — Zona User (`main/`) vs Zona Framework (`components/`)

**Anda TIDAK PERLU mengedit file di dalam `components/`.** Seluruh pekerjaan proyek cukup dilakukan di folder `main/`.
Modul **Relay**, **IMU**, dan **LCD** yang ada di `main/user_app.c` dan `components/raf_modules/` hanyalah **[CONTOH]** — Anda bebas menghapusnya (tanpa menyebabkan error kompilasi) dan menggantinya dengan sensor/aktuator proyek Anda sendiri.

| Mau Ngapain? | File yang Dibuka |
|---|---|
| Ubah pin GPIO, I2C, UART, CAN, atau alamat I2C | `main/bsp_board.h` |
| Ubah WiFi, MQTT, switch fitur (`APP_ENABLE_*`), perioda | `main/app_config.h` (salin dari `app_config.example.h`) |
| Hapus/ganti contoh Relay/IMU/LCD, tambah logika & task proyek | `main/user_app.c` (`s_user_modules[]`) |
| Pasang interrupt GPIO aman-RTOS (`raf_app_isr_attach`) | `main/user_app.c` |
| Tambah driver reusable baru (opsional, pola handle struct) | `components/raf_modules/` |

## Cara Menambah Modul (pola wajib)

```c
#include "raf_core.h"
#include "raf_app.h"

static esp_err_t sensor_init(void)          /* dipanggil sekali, sebelum task dibuat */
{
    return ESP_OK;
}

static void sensor_task(void *arg)          /* dipanggil tiap period_ms */
{
    /* baca sensor / kirim data — HARUS selesai jauh sebelum period berikutnya */
}

static const raf_module_t s_modules[] = {
    {
        .name     = "sensor",
        .required = true,
        .init     = sensor_init,
        .task = {
            .name            = "sensor",      /* maks 15 karakter */
            .period_ms       = 1000,
            .phase_ms        = 100,           /* opsional: stagger saat boot */
            .deadline_ms     = 500,           /* opsional, harus <= period_ms */
            .priority        = RAF_PRIO_MID,
            .core            = RAF_CORE_ANY,
            .stack_size      = 4096,          /* 0 = default 3072 byte */
            .callback        = sensor_task,
            .enabled_on_boot = true,
        },
    },
};

void app_main(void)
{
    ESP_ERROR_CHECK(raf_init());
    ESP_ERROR_CHECK(raf_app_register_modules(s_modules,
                    sizeof(s_modules) / sizeof(s_modules[0])));
    ESP_ERROR_CHECK(raf_start());
}
```

Template lengkap: `examples/sensor_module_example.c`.

## Aturan & Jebakan (baca sebelum menulis modul)

1. **Satu arah saat boot, dua arah saat runtime.** Urutan `init -> register -> start` wajib.
   `raf_start()` hanya boleh sekali per lifecycle. Untuk berhenti, pakai `raf_stop()`,
   lalu `raf_init()` lagi bila ingin start ulang.
2. **Perioda minimum 10 ms** (`CONFIG_FREERTOS_HZ=100`). `period_ms` yang menghasilkan
   0 tick ditolak.
3. **Nama task maksimal 15 karakter** (`RAF_CONFIG_TASK_NAME_MAX_LEN=16` termasuk NUL).
4. **`deadline_ms <= period_ms`.** `deadline_ms = 0` berarti pengecekan deadline dimatikan.
   Overrun (durasi callback > deadline) dan deadline miss (selesai setelah deadline) dihitung
   terpisah.
5. **Stack default 3072 byte.** Range yang diterima: 0 (default) atau >= 2048.
   Jangan set `RAF_CONFIG_MAX_TASKS` tinggi-tinggi tanpa menghitung heap:
   `jumlah_task x stack_size` + slot + mutex.
6. **Callback tidak boleh blocking lama.** Selama callback berjalan, task tidak mereset
   watchdog dan tidak menepati jadwal.
7. **Framework memegang TWDT global.** Timeout awal 12 detik, otomatis diperpanjang menjadi
   `max_period + 3000 ms` bila perlu. Jangan panggil `esp_task_wdt_init/reconfigure`
   di modul lain, dan jangan `esp_task_wdt_add()` task sendiri.
8. **Task yang di-disable tetap bangun tiap perioda**, hanya callback yang dilewati.
   Penghematan CPU datang dari perioda yang besar, bukan dari disable.
9. **Urutan modul di array = urutan init.** Manfaatkan ini untuk dependency
   (misal `nvs` sebelum `wifi`). Tidak ada mekanisme dependency otomatis.
10. **Komunikasi antar modul** belum disediakan core. Gunakan `raf_ringbuf`
    (`raf_ringbuf_receive()` wajib diikuti `raf_ringbuf_free()`), atau tambahkan queue sendiri.
11. **Priority 1..5** (`RAF_PRIO_BACKGROUND` .. `RAF_PRIO_REALTIME`). Jangan pakai 0.
12. **Statistik memakai mutex per task**, jadi ada overhead kecil setiap eksekusi.

## API Ringkas

Lifecycle (`raf_core`):

```c
esp_err_t raf_init(void);
esp_err_t raf_task_register(const raf_task_config_t *cfg, raf_task_id_t *out_id);
esp_err_t raf_start(void);
esp_err_t raf_stop(void);
raf_scheduler_state_t raf_get_state(void);
```

Kontrol:

```c
raf_task_enable(id) / raf_task_disable(id)
raf_task_enable_by_name("sensor") / raf_task_disable_by_name("sensor")
raf_task_set_period(id, 5000)
raf_get_task_id_by_name("sensor", &id)
```

Statistik:

```c
raf_task_get_stats(id, &st);          // atau raf_task_get_stats_by_name()
raf_reset_metrics(id); raf_reset_all_metrics();
raf_print_stats();
```

Registry modul (`raf_app`):

```c
raf_app_register_modules(modules, count);
raf_app_register_modules_ex(modules, count, ids, ids_capacity, &registered);
```

Utils (`raf_utils`): lihat `components/raf_utils/include/raf_ringbuf.h` dan
`raf_kalman.h`. Detail lengkap: `docs/STRUKTUR.md`.

## Status Komponen

| Component | Status |
|---|---|
| `raf_core` | Siap (scheduler, statistik, WDT, stop/restart) |
| `raf_app` | Siap (registry modul generik) |
| `raf_utils` | Siap (ring buffer, CRC, Kalman) |
| `raf_com` | **Fase 3a + 3d** — config, event bus, WiFi STA, netmgr (backoff 2-60 s), offline buffer (3b), command dispatcher (3c), MQTT transport (3a) aktif. Health (3d), Fase 4, soak menyusul. Kode lama di `legacy/raf_com_legacy` (tidak dibuilt). |

## Catatan OTA

`sdkconfig` memakai `CONFIG_PARTITION_TABLE_SINGLE_APP=y`, sehingga **tidak ada slot OTA**.
`esp_ota_get_next_update_partition()` akan mengembalikan `NULL`. Sebelum memakai OTA,
ganti partition table (mis. `factory` + `ota_0` + `ota_1`) dan aktifkan
`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`.
