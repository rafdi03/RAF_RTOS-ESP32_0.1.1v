# Failure Modes & Recoverability

Dokumen ini menjelaskan klasifikasi kegagalan, arti kode error, dan perilaku sistem saat terjadi gangguan di lapangan.

---

## 1. Klasifikasi Error (Failure Semantics)

Setiap error di RAF Framework masuk ke salah satu dari 3 kategori:

| Kategori | Makna | Dampak ke Sistem | Tindakan yang Diharapkan |
|---|---|---|---|
| **Recoverable** | Gangguan sementara yang bisa pulih otomatis | Operasi tertunda, retry berjalan | Tidak perlu intervensi user; pantau status/log |
| **Degraded** | Sistem tetap berjalan dengan kapasitas terbatas | Sebagian data/fitur terbuang atau dilewati | Periksa kapasitas buffer, koneksi, atau modul opsional |
| **Fatal** | Kondisi tidak aman atau resource habis | Boot dibatalkan (`ESP_ERROR_CHECK`) atau WDT reboot | Perbaiki config/hardware/stack lalu reset |

---

## 2. Katalog Error & Kontrak API Utama

### `raf_com_publish(topic, data, qos)`
- `ESP_OK`: berhasil dikirim ke MQTT, atau masuk offline buffer saat MQTT offline.
- `ESP_ERR_INVALID_ARG`: `topic` atau `data` NULL.
- `ESP_ERR_INVALID_STATE`: `raf_com` belum `RUNNING`.
- `ESP_ERR_INVALID_SIZE`: panjang `topic >= 64` atau `data >= 192` byte (ditolak, tidak dipotong diam-diam).
- `ESP_ERR_NO_MEM`: buffer penuh dan item gagal masuk setelah evict.

### `raf_task_register(config, out_id)`
- `ESP_OK`: task terdaftar.
- `ESP_ERR_INVALID_ARG`: `callback == NULL`, nama kosong, `period_ms < 1 tick` (< 10 ms), `deadline_ms > period_ms`, `priority` di luar `1..5`, `stack_size` di luar `0` atau `< 2048`.
- `ESP_ERR_INVALID_STATE`: dipanggil sebelum `raf_init()` atau setelah `raf_start()`.
- `ESP_ERR_NO_MEM`: slot penuh (`RAF_CONFIG_MAX_TASKS`) atau gagal alokasi mutex.

### `raf_com_init(cfg)`
- `ESP_OK`: config valid, state menjadi `INITIALIZED`.
- `ESP_ERR_INVALID_ARG`: config tidak valid (`device_id`, `wifi.ssid`, `mqtt.uri`, `health.topic` kosong; `keepalive_s <= 0`; `buffer_bytes == 0`). **State tetap `UNINITIALIZED`** sehingga pemanggil bisa memperbaiki config dan memanggil ulang.
- `ESP_ERR_INVALID_STATE`: sudah pernah di-init.

---

## 3. Matriks Failure Mode & Pemulihan (Troubleshooting)

| Kondisi Gagal | Kategori | Apa yang Terjadi di Sistem | Apa yang Harus Dilakukan User |
|---|---|---|---|
| **WiFi mati / router dicabut 10 menit** | Recoverable | `raf_com_wifi` publish `RAF_EV_WIFI_DOWN`. `netmgr` masuk `BACKOFF` (2s, 4s, 8s... maks 60s). Publish aplikasi masuk offline buffer. Saat router hidup lagi, `netmgr` reconnect otomatis dan buffer di-flush. | Tidak perlu aksi; pastikan `BUFFER_SIZE_BYTES` dan `BUFFER_TTL_MS` cukup untuk jendela offline yang diinginkan. |
| **Password WiFi salah** | Recoverable | `WIFI_DOWN reason=15` (`4WAY_HANDSHAKE_TIMEOUT`). Backoff naik hingga 60 s. Device **tidak** reboot-loop. | Perbaiki `APP_WIFI_SSID` / `APP_WIFI_PASSWORD` di `main/app_config.h` dan flash ulang. |
| **Broker MQTT mati 1 jam** | Degraded | `RAF_EV_MQTT_DISCONNECTED`. Publish masuk offline buffer. Jika kapasitas penuh, item **tertua** dibuang (FIFO) dan `RAF_EV_BUFFER_FULL` dikirim. Item lebih tua dari `BUFFER_TTL_MS` (default 10 menit) dibuang saat flush. | Keputusan desain sadar (bounded RAM). Naikkan `BUFFER_SIZE_BYTES` / `BUFFER_TTL_MS` jika perlu retensi lebih lama, atau periksa broker. |
| **Payload > 191 byte ke `raf_com_publish`** | Degraded | Saat offline, `raf_com_buffer_push` menolak dengan `ESP_ERR_INVALID_SIZE` dan menaikkan counter `rejected`. | Ringkas payload JSON di bawah 192 byte atau naikkan `RAF_COM_BUF_DATA_MAX`. |
| **Sensor I2C / LCD tidak terpasang** | Degraded | Modul `imu` dan `lcd` diset `.required = false`. Jika probe I2C gagal saat boot, modul dilewati dengan warning; `relay`, `uart`, `wifi`, `mqtt`, dan `health` tetap berjalan normal. | Periksa kabel SDA/SCL dan pull-up 4.7k ohm ke 3V3, lalu reset board. |
| **Task user macet / blocking lama** | Fatal | Task gagal me-reset TWDT dalam `timeout_ms` (`15000 ms` / `max_period + 3000 ms`). Dengan `RAF_CONFIG_WDT_TRIGGER_PANIC = 1`, ESP32 panic dan reboot otomatis. | Jangan pernah menonaktifkan `RAF_CONFIG_WDT_TRIGGER_PANIC` di produksi. Pecah operasi panjang atau pindahkan ke state machine non-blocking. |
| **Stack overflow / heap habis** | Fatal | ESP32 panic (`Stack canary watchpoint` / `LoadProhibited`) dan reboot. Peringatan dini dicatat `RAF_HEALTH` bila `free_heap < APP_HEAP_MIN_WARN_BYTES` (30 KB). | Periksa `stack_high_water` di `raf_print_stats()`, naikkan `stack_size` modul terkait minimal agar sisa >= 30%. |
| **Power loss saat tulis NVS (v1.1+)** | Recoverable | NVS ESP-IDF bersifat atomik per-entry; jika entry korup/belum selesai, bacaan fallback ke nilai compile-time di `app_config.h`. | Gunakan `raf_config_reset()` bila perlu mengembalikan semua setpoint ke default. |
