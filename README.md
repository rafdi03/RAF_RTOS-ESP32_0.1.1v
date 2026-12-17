# RAF Framework

Framework aplikasi RTOS 4-Layer untuk **ESP32** (teruji di **ESP32U-WROOM 4 MB**) berbasis **ESP-IDF 6.0**.
Tujuannya sederhana: developer cukup mengurus **pin**, **konfigurasi**, dan **logika proyek di folder `main/`**, tanpa harus menulis ulang scheduler, watchdog, ring buffer, driver komunikasi, logger, BLE, atau OTA dari nol.

```
main/ (Zona User: bsp_board.h + app_config.h + user_app.c)
 └── components/ (Zona Framework - tidak perlu diedit user)
      ├── raf_app      (opt-in facade raf_services + boot engine + state machine)
      ├── raf_core     (scheduler periodik, jitter/deadline stats, TWDT global)
      ├── raf_utils    (multi-instance ring buffer raf_rb_t, CRC16/32, Kalman 1D)
      ├── raf_com      (event bus, WiFi STA, netmgr, buffer, cmd, MQTT, health, UART/CAN)
      ├── raf_logger   (data logger non-blocking Flash SPIFFS / MicroSD FATFS)
      ├── raf_ble      (Bluetooth BLE NimBLE NUS non-blocking)
      ├── raf_ota      (OTA HTTP/HTTPS + bootloader rollback protection)
      ├── raf_modules  (contoh driver handle-struct: Relay, IMU, LCD - bebas hapus)
      └── raf_hal      (isolasi hardware ESP-IDF: GPIO+ISR, I2C, UART, CAN, Storage, BLE, OTA, sys)
```

---

## 1. Quickstart 3 Langkah (Siap Pakai < 10 Menit)

1. **Siapkan konfigurasi lokal** di `main/app_config.h` (atau salin dari `main/app_config.example.h`):
   ```c
   #define APP_DEVICE_ID      "esp32-dev-01-a1b2"
   #define APP_WIFI_SSID      "YOUR_WIFI_SSID"
   #define APP_WIFI_PASSWORD  "YOUR_WIFI_PASSWORD"
   ```
2. **Sesuaikan pin hardware board** di `main/bsp_board.h` (default untuk ESP32-WROOM-32; aktifkan `#define APP_BOARD_WROVER` jika memakai WROVER PSRAM).
3. **Build & Flash penuh** (wajib flash penuh pada kali pertama karena memakai `partitions.csv` 4 MB):
   ```powershell
   .\build.ps1 -p COMx flash monitor
   ```
   *(Untuk build saja tanpa flash: `.\build.ps1 build`)*

### Pantau Telemetry MQTT (Opsional)
Broker publik default `broker.emqx.io:1883` memerlukan kredensial default EMQX (`-u emqx -P public`):
```powershell
& "C:\Program Files\Mosquitto\mosquitto_sub.exe" -h broker.emqx.io -p 1883 -u emqx -P public -t "device/esp32-dev-01-a1b2/#" -v
```

---

## 2. Kebutuhan & Layout Partisi 4 MB

- **ESP-IDF**: **v6.0** (target `esp32`), kompatibel >= 5.0
- **Flash**: **4 MB** menggunakan custom partition table `partitions.csv`:
  - `ota_0`: `0x180000` (1.5 MB)
  - `ota_1`: `0x180000` (1.5 MB)
  - `storage`: `0xE0000` (896 KB SPIFFS untuk Data Logger internal flash)
  - `nvs` (`0x6000`), `otadata` (`0x2000`), `phy_init` (`0x1000`)
- **FreeRTOS Tick**: `CONFIG_FREERTOS_HZ = 100` (1 tick = 10 ms, sehingga perioda task efektif minimum 10 ms).

---

## 3. Struktur Project (Zona User vs Zona Framework)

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
    ├── STRUKTUR.md             # detail arsitektur 4-layer & referensi API lengkap
    ├── RTOS_RULES.md           # aturan RTOS (R1-R12), event bus (E1-E7), dan hardware
    ├── GUARANTEES.md           # budget eksekusi, latency event bus, boot time, worst-case
    ├── FAILURE_MODES.md        # katalog error & matriks troubleshooting
    ├── TESTING.md              # panduan uji tanpa hardware (QEMU/mock) & memori
    └── VERSIONING.md           # Semver, stability tier, desain NVS v1.1
```

---

## 4. Alur Kerja Developer — Cheat Sheet

**Anda TIDAK PERLU mengedit file di dalam `components/`.** Semua penyesuaian proyek baru dilakukan di folder `main/`.

| Mau Ngapain? | File yang Dibuka |
|---|---|
| Ubah pin GPIO, I2C, UART, CAN, MicroSD SPI, alamat I2C | `main/bsp_board.h` |
| Ubah WiFi SSID/Password, MQTT, URL OTA, nama BLE, mode Logger, perioda | `main/app_config.h` |
| Aktifkan / matikan layanan (UART/CAN, WiFi/MQTT, Logger, BLE, OTA) | `main/user_app.c` (`user_app_start()`) |
| Hapus / ganti contoh Relay, IMU, LCD & atur Task ID, Core, Prioritas | `main/user_app.c` (`s_user_modules[]`) |
| Pasang interrupt GPIO aman-RTOS (`raf_app_isr_attach`) | `main/user_app.c` |
| Tambah driver perangkat reusable baru (opsional, pola handle struct) | `components/raf_modules/` |

---

## 5. Cara Menggunakan 5 Layanan Opt-In (`raf_services`)

Di dalam `user_app_start()` pada `main/user_app.c`, setiap layanan bersifat **opt-in** dan independen. Cukup **hapus komentar (`//`)** untuk memakai, atau **tambahkan `//` / hapus barisnya** bila tidak diperlukan:

```c
raf_services_reset();

/* === PILIH LAYANAN FRAMEWORK (comment // atau hapus jika tidak dipakai) === */
(void)raf_service_wired_enable(com_cfg, on_link_rx_line, NULL); /* UART / CAN (C01/C02) */
(void)raf_service_wifi_mqtt_enable(com_cfg);                    /* WiFi + MQTT + Health */
(void)raf_service_logger_enable(&logger_cfg);                   /* Data Logger Flash/SD */
(void)raf_service_ble_enable(&ble_cfg, on_ble_rx_line, NULL);   /* Bluetooth BLE (NimBLE) */
(void)raf_service_ota_enable(&ota_cfg);                         /* OTA + Rollback */

return raf_services_boot(s_user_modules,
                         sizeof(s_user_modules) / sizeof(s_user_modules[0]));
```

* Mematikan layanan apa pun **tidak akan menyebabkan error kompilasi maupun boot gagal**, dan task serta RAM untuk layanan tersebut tidak dibuat saat boot.
* Pemanggilan fungsi seperti `raf_logger_write()` atau `raf_ble_send()` di task sensor otomatis menjadi *no-op* yang aman jika layanannya tidak diaktifkan.

> **Catatan Jujur tentang Ukuran Flash BLE:**
> Meng-comment `raf_service_ble_enable()` memang menonaktifkan task & RAM BLE saat runtime, tetapi **binary NimBLE (~250 KB Flash) tetap ikut ter-link kecuali `CONFIG_BT_ENABLED` dimatikan di `idf.py menuconfig` / `sdkconfig`**. Jika `CONFIG_BT_ENABLED` dimatikan, `raf_hal_ble.c` otomatis mengompilasi stub ringan (`ESP_ERR_NOT_SUPPORTED`) tanpa error.

---

## 6. Tutorial Fitur Utama & Daftar Perintah Interaktif

### A. Wired Link: UART <-> CAN Bus (`C01` / `C02` + Auto-Fallback)
* Pengiriman data kabel bekerja **by-request** lewat TX Ring Buffer (`raf_rb_t`, 2048 B) dan task TX terpisah (`raf_link_tx`), sehingga pembacaan RX dan task sensor tidak pernah terblokir saat burst data.
* Kirim **`C01`** (lewat UART atau CAN) untuk mengaktifkan jalur **UART** (default 115200 bps).
* Kirim **`C02`** (lewat UART atau CAN) untuk beralih ke **CAN Bus (TWAI, 500 kbps)**. Jika transceiver CAN tidak terdeteksi atau bus masuk kondisi `BUS_OFF`, sistem otomatis **tetap menggunakan UART** (fallback tanpa kehilangan data).

### B. Data Logger Modular (`Flash SPIFFS` / `MicroSD FATFS` / `AUTO`)
* Pilih media penyimpanan di `main/app_config.h`:
  * `RAF_STORAGE_FLASH`: simpan ke partisi internal `storage` (`/storage/data.log`).
  * `RAF_STORAGE_SD_SPI`: simpan ke MicroSD card via SPI (`/sdcard/data.log`, pin di `main/bsp_board.h`).
  * `RAF_STORAGE_AUTO`: coba mount MicroSD terlebih dahulu; jika tidak ada kartu SD, otomatis fallback ke Flash SPIFFS.
* Pencatatan memakai `raf_logger_write("TAG", "pesan")` (non-blocking lewat `raf_rb_t` 4096 B), dengan rotasi file otomatis (`data.log` -> `data.log.bak`) dan pembacaan thread-safe (`raf_logger_read_lines`).

### C. Bluetooth BLE (`NimBLE` Nordic UART Service)
* Perangkat di-advertise dengan nama `APP_BLE_DEVICE_NAME` (default `"RAF-ESP32"`).
* Menggunakan **Nordic UART Service (NUS)**:
  * Service UUID: `6E400001-B5A3-F393-E0A9-E50E24DCCA9E`
  * RX Write Characteristic: `6E400002-B5A3-F393-E0A9-E50E24DCCA9E`
  * TX Notify Characteristic: `6E400003-B5A3-F393-E0A9-E50E24DCCA9E`
* **Cara tes dari HP**: buka aplikasi *nRF Connect* / *Serial Bluetooth Terminal* (BLE) -> sambungkan ke `RAF-ESP32` -> aktifkan **Notify** pada karakteristik TX -> tulis perintah teks (mis. `STATUS` atau `CONFIG`) ke karakteristik RX.

### D. OTA Firmware Update + Rollback Protection
* Menggunakan 2 slot aplikasi (`ota_0` dan `ota_1`, masing-masing 1.5 MB) serta `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`.
* Saat firmware baru berhasil boot dan `raf_ota_init()` dipanggil, image otomatis dikonfirmasi valid (`esp_ota_mark_app_valid_cancel_rollback()`). Jika firmware baru crash sebelum sempat konfirmasi, bootloader ESP-IDF otomatis rollback ke partisi sebelumnya.
* Download OTA berjalan di task terpisah (`raf_ota`) dan dapat dipicu lewat perintah teks maupun topik MQTT `device/<id>/cmd/ota`.

### E. Tabel Perintah Interaktif (Berlaku di UART, CAN Bus, dan BLE)

| Perintah | Fungsi |
|---|---|
| `C01` | Pilih transport kabel **UART** |
| `C02` | Pilih transport kabel **CAN Bus** (auto-fallback ke UART jika tidak terdeteksi) |
| `STATUS` / `DATA` | Ambil snapshot JSON status device, sensor, WiFi/MQTT/BLE, partisi OTA, dan free heap |
| `CONFIG` | Lihat layanan yang aktif (`wired`, `wifi_mqtt`, `logger`, `ble`, `ota`) dan link aktif |
| `LOG READ` | Baca hingga 32 baris isi file Data Logger |
| `LOG STATS` | Cek statistik Data Logger (`healthy`, `backend`, `queued`, `written`, `drop`, `rot`, `bytes`) |
| `LOG CLEAR` | Hapus file log (`data.log` dan `data.log.bak`) |
| `OTA` | Mulai update firmware OTA menggunakan `APP_OTA_DEFAULT_URL` |
| `OTA <url>` | Mulai update firmware OTA dari URL custom (`http://...` atau `https://...`) |
| `OTA STATUS` | Cek status OTA (`IDLE`/`IN_PROGRESS`/`SUCCESS`/`FAILED`) dan partisi aktif |
| `RELAY ON` / `OFF` / `TOGGLE` | Kontrol contoh modul Relay |
| `STATS` | Cetak metrik scheduler (`RAF METRICS`) ke serial console |
| `REBOOT` | Restart ESP32 |

---

## 7. Tutorial Pengeditan untuk Proyek Baru

### 1. Menghapus atau Mengganti Contoh Relay / IMU / LCD
Modul **Relay**, **IMU**, dan **LCD** di `main/user_app.c` serta `components/raf_modules/` hanyalah **[CONTOH]**:
* **Opsi A (cepat)**: Hapus blok `[CONTOH 1/2/3]` dan entri-nya di `s_user_modules[]` pada `main/user_app.c`.
* **Opsi B (hapus file driver)**: Hapus `raf_mod_imu.*` / `raf_mod_lcd.*` / `raf_mod_relay.*` dari `components/raf_modules/`. Kompilasi tetap berjalan karena `raf_modules.h` memakai guard `#if __has_include(...)` dan `RAF_HAS_MOD_*`.

### 2. Mengatur Urutan Task ID, Prioritas, Core, dan Perioda
Edit array `s_user_modules[]` di `main/user_app.c`:
* **Urutan elemen di array = Task ID** (`#1`, `#2`, `#3`, ...) pada log `RAF METRICS`.
* `.priority`: `RAF_PRIO_BACKGROUND` (1) .. `RAF_PRIO_REALTIME` (5). **Jangan gunakan 0.**
* `.core`: `RAF_CORE_0`, `RAF_CORE_1`, atau `RAF_CORE_ANY`.
* `.period_ms`: minimum `10` ms (1 tick pada `HZ=100`).
* `.deadline_ms`: `0` (nonaktif) atau `<= period_ms`.

### 3. Memasang GPIO Interrupt Aman-RTOS
`raf_app_isr_init()` sudah dipanggil otomatis saat boot. Di `main/user_app.c`, cukup daftarkan callback (berjalan aman di konteks task `raf_isr`, bukan ISR mentah):
```c
static void on_button_press(int gpio_num, int level, uint64_t ts_us, void *ctx)
{
    /* aman memanggil raf_logger_write(), raf_com_link_send(), dll. */
}

/* Pasang di fungsi init modul Anda: */
raf_app_isr_attach(PIN_BUTTON, RAF_ISR_NEGEDGE, true, false, on_button_press, NULL);
```

### 4. Menambah Driver Baru (Pola 4-Layer Handle Struct)
Jika ingin menambah driver reusable di `components/raf_modules/`:
1. Akses peripheral hanya lewat `raf_hal_*` (`raf_hal_i2c.h`, `raf_hal_gpio.h`, dll.) — **jangan** `#include "driver/..."` atau `raf_com.h` di dalam driver.
2. Simpan state perangkat di dalam struct handle (contoh: `typedef struct { ... } my_sensor_t;`), bukan variabel `static` global.
3. Sediakan fungsi `my_sensor_configure()`, `my_sensor_init()`, `my_sensor_read()`.

---

## 8. Aturan Penting & Jebakan (Wajib Diikuti)

1. **File `.c`/`.h` wajib ASCII murni.** Hindari karakter Unicode seperti em-dash, panah, atau simbol di file sumber agar console Windows (`cp1252`) tidak crash saat kompilasi. Jangan memakai fitur editor *convert to uppercase* (`#DEFINE`, `0X27` invalid).
2. **Jangan pernah commit kredensial WiFi asli.** Isi `main/app_config.h` hanya secara lokal dan pastikan `git diff` bersih sebelum `push` (gunakan `main/app_config.example.h` sebagai acuan template).
3. **Callback task & event bus tidak boleh blocking lama.** Selama callback macet, TWDT tidak di-feed dan jadwal task terganggu. Subscriber `raf_com_event` harus `< 100 us` (lihat `docs/RTOS_RULES.md`).
4. **Hindari `malloc`/`free` di dalam loop task.** Gunakan buffer statis, object pool, atau `raf_rb_t` agar bebas dari *heap fragmentation* jangka panjang.
5. **Framework memegang TWDT global.** Jangan memanggil `esp_task_wdt_init()` atau `esp_task_wdt_add()` secara manual di modul user.
6. **Batas ukuran nama task**: maksimal 15 karakter (`RAF_CONFIG_TASK_NAME_MAX_LEN=16` termasuk NUL). Stack default `3072` byte (atau `>= 2048` byte).
7. **QEMU (opsional)**: Emulator QEMU tidak mengemulasikan PHY WiFi/BT; set `APP_ENABLE_WIFI 0` dan nonaktifkan BLE saat menguji boot di emulator, lalu kembalikan sebelum flash ke board fisik.

---

## 9. Status Komponen & Kesiapan Produksi

| Komponen | Layer | Status |
|---|---|---|
| `raf_hal` | Layer 1 (HAL) | Siap (`gpio`+ISR, shared `i2c`, `uart`, `can` TWAI, `storage` Flash/SD, `ble` NimBLE, `ota`+rollback, `sys`) |
| `raf_modules` | Layer 2 (Drivers) | Siap (`raf_relay_t`, `raf_imu_t`, `raf_lcd_t` handle-struct sebagai contoh plug-and-play) |
| `raf_core` | Layer 3 (RTOS) | Siap (scheduler periodik, metrik jitter/overrun/deadline, TWDT auto-expand, lifecycle restart) |
| `raf_utils` | Layer 3 (Utils) | Siap (multi-instance `raf_rb_t` + backward-compatible `raf_ringbuf`, CRC16/32, Kalman 1D) |
| `raf_com` | Layer 3 (Com) | Siap (event bus, WiFi STA, netmgr backoff 2-60s, offline buffer, cmd dispatcher, MQTT+LWT, health JSON, UART+CAN link router) |
| `raf_logger` | Layer 3 (Storage) | Siap (non-blocking ring buffer writer, rotasi file, thread-safe read/clear Flash & SD Card) |
| `raf_ble` | Layer 3 (BLE) | Siap (NimBLE GATT NUS, non-blocking TX ring buffer, RX callback) |
| `raf_ota` | Layer 3 (OTA) | Siap (HTTP/HTTPS OTA background task + rollback auto-confirm) |
| `raf_app` | Layer 4 (Engine) | Siap (boot engine generik, opt-in facade `raf_services`, app state machine) |

Detail kontrak RTOS, API tiap komponen, dan troubleshooting tersedia di `docs/STRUKTUR.md`, `docs/RTOS_RULES.md`, `docs/GUARANTEES.md`, `docs/FAILURE_MODES.md`, dan `docs/TESTING.md`.
