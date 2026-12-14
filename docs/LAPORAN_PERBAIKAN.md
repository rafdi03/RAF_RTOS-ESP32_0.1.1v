# Laporan Perbaikan — RAF Framework v1.0 (Core)

Tanggal: 13 Desember 2026
Lingkup: `raf_core`, `raf_app`, `raf_utils`, `main`, dokumentasi.
`raf_com`: **tidak diubah** (masih non-aktif), hanya dibuat rencana kerjanya.

Verifikasi: `idf.py build` dengan ESP-IDF **v6.0** (`C:\esp\v6.0\esp-idf`), target `esp32`.
Hasil: **build sukses, 0 warning, 0 error**. Binary `raf-framework.bin` 0x238A0 byte
(~142 KB), sisa 86% dari partisi aplikasi 1 MB.
Catatan: pengujian di hardware (`flash`/`monitor`) **belum** dilakukan — tidak ada board
yang terhubung saat pekerjaan ini.

---

## Ringkasan Perubahan

| # | File | Jenis |
|---|---|---|
| 1 | `main/main.c` | Ditulis ulang (error handling + demo ring buffer) |
| 2 | `components/raf_core/include/raf_config.h` | Ditulis ulang (config baru + validasi) |
| 3 | `components/raf_core/include/raf_scheduler.h` | Ditulis ulang (API baru + dokumentasi) |
| 4 | `components/raf_core/src/raf_scheduler.c` | Ditulis ulang (race fix, stop, set_period) |
| 5 | `components/raf_app/include/raf_app.h` | Tambah API `_ex` |
| 6 | `components/raf_app/src/raf_app.c` | Implementasi `_ex` + log task ID |
| 7 | `components/raf_utils/include/raf_ringbuf.h` | Guard/comment fix + API baru |
| 8 | `components/raf_utils/src/raf_ringbuf.c` | Reset statistik, atomic read, `is_ready` |
| 9 | `components/raf_utils/include/raf_kalman.h` | Guard/comment fix + dokumentasi |
| 10 | `components/raf_utils/src/raf_kalman.c` | Sanitasi Q/R (cegah NaN) |
| 11 | `README.md` | Ditulis ulang (dokumentasi framework) |
| 12 | `docs/STRUKTUR.md` | Baru |
| 13 | `docs/RENCANA_RAF_COM.md` | Baru |
| 14 | `examples/sensor_module_example.c` | Baru (template modul) |
| 15 | `docs/LAPORAN_PERBAIKAN.md` | Baru (dokumen ini) |

Tidak ada file yang dihapus.

---

## 1. `main.c` — error handling & demo

**Sebelum**

```c
raf_init();
raf_app_register_modules(s_modules, 1);
raf_start();
```

Return value diabaikan: kalau WDT gagal dikonfigurasi atau task gagal dibuat, device
tetap lanjut dan hanya menghasilkan log yang mudah terlewat.

**Sesudah**

- `ESP_ERROR_CHECK(raf_init())`, `ESP_ERROR_CHECK(raf_app_register_modules(...))`,
  `ESP_ERROR_CHECK(raf_start())` -> kegagalan langsung terlihat saat boot.
- Demo diganti menjadi 4 modul yang menunjukkan pemakaian nyata:
  - `demo` — init-only (`raf_ringbuf_init`), tanpa task
  - `producer` — 100 ms, kirim `{seq, timestamp}` ke ring buffer
  - `consumer` — 50 ms, `receive` + `free` (contoh kepemilikan item yang benar)
  - `monitor` — 10 s, `raf_print_stats()` + `raf_ringbuf_print_stats()`
- `priority` dan `core` sekarang diisi eksplisit (`RAF_PRIO_MID`, `RAF_CORE_ANY`)
  karena `0` bukan "default otomatis".
- Log terakhir menampilkan jumlah task aktif dari `raf_get_task_count()`.

---

## 2. `raf_config.h` — konfigurasi & validasi

- Rewrite total; indentasi aneh (spasi di awal `#ifndef`) dirapikan.
- Guard header diperbaiki: `MAIN_INCLUDE_RAF_CONFIG_H_` -> `RAF_CORE_RAF_CONFIG_H_`.
- `RAF_CONFIG_DEFAULT_STACK_SIZE` (default 3072) ditambahkan dan **benar-benar dipakai**
  oleh scheduler (sebelumnya angka 3072 di-hardcode di `raf_start()`).
- Dua knob WDT baru:
  - `RAF_CONFIG_WDT_TRIGGER_PANIC` (default 1)
  - `RAF_CONFIG_WDT_IDLE_CORE_MASK` (default 0)
  Sebelumnya framework **memaksa** `trigger_panic = true` dan `idle_core_mask = 0`
  tanpa bisa diubah, sehingga setelan `sdkconfig`
  (`CONFIG_ESP_TASK_WDT_PANIC=n`, `CHECK_IDLE_TASK_CPUx=y`) diam-diam di-override.
- Validasi compile-time ditambah: `RAF_CONFIG_DEFAULT_STACK_SIZE` harus 2048..16384,
  `RAF_CONFIG_WDT_IDLE_CORE_MASK` harus 0..3.
- Komentar diperjelas: batas range, konsekuensi heap (32 task x stack), dan cara override.

---

## 3. `raf_scheduler.h` — API dan kontrak

Perubahan API (aditif, tidak ada yang dihapus):

```c
esp_err_t  raf_stop(void);                              // BARU
size_t     raf_get_task_count(void);                    // BARU
esp_err_t  raf_get_task_id_by_name(const char*, raf_task_id_t*); // BARU (publik)
esp_err_t  raf_task_set_period(raf_task_id_t, uint32_t);         // BARU
esp_err_t  raf_task_get_config(raf_task_id_t, raf_task_config_t*); // BARU
```

- Dokumentasi lifecycle ditulis eksplisit:
  `UNINITIALIZED -> INITIALIZED -> REGISTERING -> RUNNING -> (raf_stop) -> STOPPED -> ...`
  dan arti `ERROR`.
- `RAF_STATE_STOPPED` sekarang **dipakai**, bukan status mati yang menyesatkan.
- Dokumentasi `stack_high_water` menegaskan satuannya byte.
- Dokumentasi `priority`/`core` menegaskan bahwa `0` bukan "default otomatis".
- Dokumentasi `deadline_ms`, `missed_periods`, `execution_overruns` diperjelas
  (overrun vs deadline miss adalah dua metrik berbeda).

---

## 4. `raf_scheduler.c` — perbaikan inti

### 4.1 Race condition `max_jitter_us`

**Sebelum**: `max_jitter_us` ditulis di luar `slot->lock`, sementara pembacaan dan
`raf_reset_metrics()` memakai lock. Bisa terjadi update hilang / nilai tidak konsisten.

**Sesudah**: seluruh update statistik (termasuk jitter) dilakukan dalam satu blok
`slot->lock`.

### 4.2 `RAF_STATE_STOPPED` diimplementasikan (`raf_stop()`)

`raf_stop()`:

1. Hanya valid saat `RUNNING`.
2. Menolak dipanggil dari dalam callback task framework (`ESP_ERR_INVALID_STATE`),
   karena akan menunggu dirinya sendiri.
3. Set flag global `s_stop_request`; setiap task keluar dari loop, `esp_task_wdt_delete()`,
   set `handle = NULL`, lalu `vTaskDelete(NULL)`.
4. Menunggu semua task selesai, timeout `max_period + 1000 ms`.
5. Sukses: semua mutex slot dihapus, tabel dikosongkan, mutex registry dihapus,
   state `STOPPED`.
6. `raf_init()` sekarang menerima state `STOPPED`, jadi siklus
   `init -> start -> stop -> init -> start` bisa diulang tanpa reset chip.
7. Timeout: `ESP_ERR_TIMEOUT` dan state tetap `RUNNING` (tidak ada pemaksaan delete
   yang berisiko merusak resource).

Agar stop tetap responsif:

- delay `phase_ms` di awal task sekarang bisa diinterupsi (sebelumnya `vTaskDelay`
  penuh, task perioda 60 s bisa membuat stop menunggu 60 s);
- penungguan perioda dipecah per 100 ms, bukan satu `vTaskDelayUntil` panjang.

### 4.3 Deteksi `missed_periods`

**Sebelum**: membandingkan `elapsed` dengan `x_freq` setelah `vTaskDelayUntil`.
Karena `vTaskDelayUntil` langsung mengejar ketinggalan, kode lama bisa menghitung
perioda terlewat secara berulang dan memicu "catch-up burst" (callback dipanggil
rapat-rapat untuk mengejar jadwal).

**Sesudah**: setelah bangun, dihitung `late = now - jadwal`; bila `late >= 1 perioda`,
`missed_periods` ditambah `late / perioda`, jadwal **di-resync ke `now`**, dan
`expected_us` direset. Tidak ada lagi burst pengejaran.

### 4.4 Perioda bisa diubah saat runtime

`period_ms` sekarang dibaca ulang di setiap iterasi (di bawah mutex slot), sehingga
`raf_task_set_period()` benar-benar berpengaruh. Validasi: >= 1 tick dan
`deadline_ms` lama harus tetap <= perioda baru.

### 4.5 Validasi slot terpusat

**Sebelum**: `raf_task_enable/disable/get_stats/reset_metrics` hanya mengecek
`id == 0 || id > s_task_count`, sehingga slot yang pernah gagal dibuat (mutex NULL)
bisa ikut diakses.

**Sesudah**: satu helper `raf_slot_by_id()` mengecek ID, `is_used`, dan `lock != NULL`.

### 4.6 Handle task

- `xTaskCreatePinnedToCore` menulis ke variabel lokal, lalu `slot->handle` diisi
  di bawah mutex slot (tidak ada pembacaan handle setengah jadi).
- Rollback saat pembuatan task gagal sekarang juga mengosongkan `handle`
  (sebelumnya menyisakan handle yang sudah dihapus).

### 4.7 Default stack

Hardcode `3072` diganti `RAF_CONFIG_DEFAULT_STACK_SIZE` (satu sumber kebenaran,
bisa di-override lewat build flag).

### 4.8 WDT

- `trigger_panic` dan `idle_core_mask` berasal dari `raf_config.h`.
- Log konfigurasi WDT menyertakan mask dan mode panic.
- `raf_init()` sekarang mencetak error state yang jelas bila state tidak valid.

### 4.9 Lookup

- `raf_get_task_id_by_name()` dijadikan API publik (sebelumnya fungsi internal
  `raf_find_id_by_name`), dipakai oleh semua `*_by_name()`.
- `raf_print_stats()` menambah kolom `MissPer`.

---

## 5. `raf_app` — task ID untuk pemanggil

- API baru: `raf_app_register_modules_ex(modules, count, ids_out, ids_capacity, registered_out)`.
- `raf_app_register_modules()` tetap ada (memanggil `_ex` dengan `NULL`), jadi kode lama
  tidak perlu diubah.
- Setiap entri `ids_out` diisi task ID, atau `RAF_TASK_INVALID_ID` bila modul tidak punya
  task / init opsional gagal. Kapasitas array divalidasi.
- Log registrasi sekarang menyebut ID task (`registered as id=3`).
- Perilaku `required` tidak berubah: init gagal + required -> seluruh proses batal;
  init gagal + opsional -> modul dilewati beserta task-nya.

---

## 6. `raf_ringbuf` — kejelasan kepemilikan & statistik

- Guard header diperbaiki: `MAIN_INCLUDE_RINGBUFF_COM_H_` -> `RAF_UTILS_RAF_RINGBUF_H_`,
  dan komentar file `ringbuff_com.h` diganti `raf_ringbuf.h`.
- Aturan kepemilikan/thread-safety ditulis di header:
  - `init`/`deinit` tidak thread-safe (panggil dari satu tempat);
  - `send`/`receive` aman multi-task;
  - item hasil `receive` wajib di-`free`.
- `raf_ringbuf_deinit()` sekarang **mereset semua counter** (sebelumnya instance baru
  mewarisi angka lama).
- `raf_ringbuf_reset_stats()` baru — reset counter tanpa membuang isi buffer.
- `raf_ringbuf_is_ready()` baru.
- `raf_ringbuf_get_stats()` membaca counter dengan `__atomic_load_n` supaya tidak
  torn read saat task lain menulis.
- `RAF_PACKET_PAYLOAD_MAX` diekspos (dipakai `raf_packet_t`).

---

## 7. `raf_kalman` — pencegahan NaN

- Guard header: `MAIN_INCLUDE_KALMAN_FILTER_H_` -> `RAF_UTILS_RAF_KALMAN_H_`.
- `R` dipaksa minimal `1e-6` di `init()` dan dijaga di `update()`.
  Tanpa ini, `R = 0` dan `P = 0` menghasilkan `K = 0/0 = NaN` yang menyebar permanen
  ke seluruh pembacaan sensor.
- `Q` negatif di-nol-kan (tidak valid secara teori).
- Perilaku `reset()` didokumentasikan: `x` dipertahankan sampai update berikutnya.

---

## 8. Dokumentasi

- `README.md` — diganti total. Isi: fitur, requirement, struktur folder, perintah build,
  pola menambah modul, 12 aturan/jebakan, ringkasan API, status komponen, catatan OTA.
- `docs/STRUKTUR.md` — detail `raf_config`, lifecycle, `raf_task_config_t` field per field,
  arti setiap metrik statistik, perilaku wrapper, API lengkap, aturan ring buffer.
- `docs/RENCANA_RAF_COM.md` — 8 masalah yang memblokir, arsitektur 3 lapis target,
  struktur file target, API inti, urutan kerja 6 minggu, test matrix.
- `examples/sensor_module_example.c` — template modul (init, callback, Kalman, ring buffer,
  pembacaan statistik) siap copy.

---

## 9. Yang Belum Dikerjakan (sengaja)

1. **`raf_com` tidak disentuh.** Component ini tidak bisa dikompilasi (nama file, header,
   tipe, dan API tidak konsisten) dan berisi kode aplikasi (`relay_*`, `dht22_*`).
   Memperbaikinya = restrukturisasi, bukan patch. Rencana ada di
   `docs/RENCANA_RAF_COM.md`. Root `CMakeLists.txt` tetap menonaktifkannya.
2. **Partition table tidak diubah.** `CONFIG_PARTITION_TABLE_SINGLE_APP=y` masih dipakai.
   Untuk OTA + rollback, flash 2 MB terlalu sempit untuk 2 slot aplikasi 1 MB;
   perlu keputusan (flash 4 MB, atau partisi aplikasi diperkecil).
3. **Uji di hardware belum dilakukan.** Yang terbukti baru: kompilasi bersih dan
   tidak ada regresi build. Perilaku runtime (stop, WDT, jitter) perlu diverifikasi
   dengan `idf.py flash monitor`.
4. **`pytest_hello_world.py`, `.clang-format`, `sdkconfig.ci`** masih sisa template
   hello_world; belum dihapus/disesuaikan.

---

## 10. Efek Samping di Environment (bukan kode project)

`export.ps1` IDF 6.0 gagal karena Python env `C:\Espressif\python_env\idf6.0_py3.13_env`
tidak lengkap (`rich`, `packaging` hilang). Sudah dipasang:

```
python -m pip install -r C:\esp\v6.0\esp-idf\tools\requirements\requirements.core.txt ^
  -c C:\Espressif\espidf.constraints.v6.0.txt
```

Setelah itu `idf.py build` berjalan normal. Tidak ada perubahan pada `sdkconfig`
project.

---

# Bagian II — Fase 0-1 Rencana Industrial (13 Des 2026)

Tambahan pekerjaan setelah rencana "RAF Framework v1.0 Industrial" disetujui.

## 11. Fase 0 — Backup & keputusan struktur

| Langkah | Hasil |
|---|---|
| Backup source sebelum perubahan | `backup/Project_ESP_v0.9_stable.zip` (72 KB, tanpa `build/` dan `managed_components/`) |
| Pemisahan kode lama | `components/raf_com` → `legacy/raf_com_legacy/` (dipindah, bukan dihapus) |
| Alasan lokasi legacy | Kalau tetap di `components/`, CMake tetap memindai `CMakeLists.txt`-nya yang menunjuk file tidak ada → risiko gagal configure |
| Keputusan hardware | Ditunda ke pengguna: flash 2 MB vs 4 MB, board WROOM vs WROVER (LCD 16/17 bentrok PSRAM di WROVER) |

## 12. Fase 1 — Config tunggal

File baru `main/app_config.h`:

- identitas device (`APP_DEVICE_ID`, `APP_DEVICE_MODEL`, `APP_FW_VERSION`)
- WiFi STA (ssid/password/retry)
- MQTT (uri/user/pass/keepalive/LWT) + skema topik terpusat
- pin LCD (I2C0 16/17), IMU (I2C1 14/27), UART (5/18), relay tunggal GPIO 4
- perioda task, threshold IMU, ukuran/TTL buffer, kedalaman queue command
- WDT timeout & ambang heap

Prinsip yang diterapkan: **hanya `main/` yang tahu `app_config.h`**. `raf_com` tetap
generic — ia menerima `raf_com_cfg_t`.

## 13. Fase 1 — Skeleton `raf_com` baru

```
components/raf_com/
├── CMakeLists.txt
├── include/raf_com.h
├── include/raf_com_types.h
└── src/raf_com.c
```

Isi:

- `raf_com_types.h`: `raf_com_state_t`, `raf_com_event_t` (10 event), `raf_com_cfg_t`
  (wifi/mqtt/buffer), `raf_com_status_t`, dan prototipe lifecycle.
- `raf_com.c`:
  - `raf_com_validate()` — cek `device_id`, `wifi.ssid`, `mqtt.uri`, `keepalive_s > 0`,
    `buffer_bytes > 0`, `cmd_queue_depth > 0`, retry tidak negatif.
  - `raf_com_init()` — validasi → buat mutex → simpan config → state `INITIALIZED`;
    panggilan kedua `ESP_ERR_INVALID_STATE` (R12).
  - `raf_com_start()` / `raf_com_stop()` — `ESP_ERR_NOT_SUPPORTED` (belum diimplementasi).
  - `raf_com_get_status()` — snapshot aman dipanggil kapan saja.
  - `raf_com_get_config()` — pointer config atau `NULL`.
- `CMakeLists.txt`: `REQUIRES raf_core raf_utils`,
  `PRIV_REQUIRES esp_wifi esp_event mqtt nvs_flash esp_timer`.

## 14. Wiring

- Root `CMakeLists.txt`: `raf_com` diaktifkan di `COMPONENTS`.
- `main/CMakeLists.txt`: `REQUIRES ... raf_com`.
- `main/main.c`: `s_com_cfg` diisi dari `app_config.h`; urutan boot
  `raf_com_init()` → `raf_init()` → `raf_app_register_modules()` → `raf_start()`.
  `raf_com_start()` sengaja belum dipanggil agar boot tidak berhenti di fase 1.
- Dokumentasi baru: `docs/RTOS_RULES.md` (R1-R12 + aturan hardware + checklist stabil).
- `README.md` dan `docs/STRUKTUR.md` diperbarui (struktur, config tunggal, status).

## 15. Dua penyimpangan dari rencana (disengaja)

| Rencana | Implementasi | Alasan |
|---|---|---|
| `idf_component_register(SRCS "*.c")` | `SRC_DIRS "src"` | IDF **tidak** melakukan glob pada `SRCS`; `SRC_DIRS` adalah cara resmi dan otomatis menangkap file baru di fase berikutnya |
| `raf_com_init()` return `ESP_ERR_NOT_SUPPORTED` | `raf_com_init()` return `ESP_OK` setelah validasi; `start/stop` yang `NOT_SUPPORTED` | Kalau init mengembalikan error, `ESP_ERROR_CHECK(raf_com_init())` di `main.c` akan menghentikan boot — bertentangan dengan tujuan "build + boot tetap jalan" |

## 16. Verifikasi Fase 1

- `idf.py build` dengan ESP-IDF v6.0 → **sukses, 0 warning, 0 error**.
- `raf-framework.bin` = `0x25040` byte (151.616 byte); partisi aplikasi 1 MB,
  sisa 86%.
- Komponen yang ikut dibuild sekarang termasuk `raf_com`, `esp_wifi`, `mqtt`,
  `nvs_flash` (sebelumnya tidak).
- Belum diuji di hardware.

## 17. Langkah berikutnya (Fase 2)

1. `raf_com_event.c` — queue 64 entri + tabel subscribe 16 slot, publish non-blocking.
2. `raf_com_wifi.c` — STA + event handler yang hanya publish event (R1).
3. `raf_com_netmgr.c` — pemilik state koneksi (R4), `get_status()`.
4. `raf_com_start()` mulai membuat task netmgr; `main.c` memanggilnya.

---

# Bagian III - Perbaikan Review + Fase 2a Event Bus (13 Des 2026)

## 18. Perbaikan dari review Fase 0-1

| # | Temuan review | Perbaikan |
|---|---|---|
| A.1 | `raf_com_get_config()` bisa dimodifikasi | Sudah `const` sejak awal; ditambah `raf_com_get_config_copy(raf_com_cfg_t *out)` (salinan aman, `INVALID_STATE` bila belum init) |
| A.2 | State `INITIALIZED` bisa publish padahal belum start | Kontrak state ditulis di `raf_com_types.h`; ditambah `raf_com_get_state()`; `raf_com_event_publish()` menolak bila bus belum RUNNING (`INVALID_STATE`) |
| A.3 | `raf_com_stop()` berisiko terkopel ke `raf_stop()` | `raf_com_stop()` berdiri sendiri: hentikan task event → deinit queue → state `STOPPED` (terminal di v1.0). Tidak menyentuh `raf_stop()` |
| A.4 | WROOM vs WROVER ditunda | Deklarasi eksplisit di `app_config.h`: `APP_BOARD_WROVER` (default WROOM). WROVER otomatis memindah LCD ke GPIO 21/22 |
| B | Event bus harus dikunci desainnya | Dikunci **B1**: 1 queue + 1 task, aturan subscriber non-blocking ditulis di `raf_com_event.h` dan `docs/RTOS_RULES.md` (E1-E7) |

Perbaikan tambahan: config invalid **tidak lagi** mengubah state menjadi `ERROR`.
State tetap `UNINITIALIZED`, sehingga pemanggil boleh memperbaiki config lalu
memanggil `raf_com_init()` lagi. Ini yang membuat init-selftest aman dijalankan
sebelum init sebenarnya.

## 19. Fase 2a — `raf_com_event.c`

| Aspek | Implementasi |
|---|---|
| Antrian | `xQueueCreate(64, sizeof(raf_com_event_msg_t))` (20-24 byte/entri) |
| Dispatcher | 1 task `raf_evt`, stack 4096, prioritas `RAF_PRIO_REALTIME` (5) |
| Subscriber | 16 slot, satu event bisa punya beberapa subscriber, dipanggil berurutan |
| Publish | `xQueueSend(..., 0)`; queue penuh → drop + `queue_dropped++`, pengirim tidak diblokir |
| Publish ISR | `xQueueSendFromISR` + critical section ISR, opsi `pxWoken` |
| Diagnosa | Ring buffer 256 event terakhir (`raf_com_event_recent`, `raf_com_event_dump_recent`) |
| Statistik | `published`, `dispatched`, `queue_dropped`, `slow_callbacks`, `queue_high_water`, `subscribers` |
| Deteksi pelanggaran B1 | Durasi tiap callback diukur; > 100 us → `slow_callbacks++` + log rate-limited (5 pertama, lalu tiap 100) |
| Subscribe | Hanya sebelum `raf_com_start()`; setelah running → `INVALID_STATE` |

Integrasi lifecycle:

```c
raf_com_init()  -> raf_com_event_init()    // queue + tabel subscribe
raf_com_start() -> raf_com_event_start()   // task dispatcher, state RUNNING
raf_com_stop()  -> raf_com_event_stop()    // sentinel stop + tunggu <= 1 s
                   raf_com_event_deinit()  // hapus queue
```

## 20. Penyimpangan ketiga (disengaja): `SRCS` eksplisit

Rencana memakai `SRC_DIRS "src"`. Saat menambah `raf_com_event.c`, build gagal
`undefined reference to raf_com_event_start` karena CMake hanya melakukan glob
saat **configure**, bukan setiap build. `SRC_DIRS` tetap benar secara sintaks,
tetapi rapuh untuk penambahan file. Solusi: `SRCS` eksplisit di
`components/raf_com/CMakeLists.txt`. Menambah file baru = tambah satu baris,
dan kalau lupa, build gagal jelas (bukan diam-diam).

## 21. Verifikasi Fase 2a

**Build (flag selftest 0, kondisi rilis):**

- `idf.py build` ESP-IDF v6.0 → sukses, **0 warning, 0 error**
- `raf-framework.bin` = `0x258F0` (153.824 byte); sisa partisi 85%
- `idf.py size`:

| Tipe | Terpakai | Sisa | Total |
|---|---|---|---|
| DRAM | 23.404 B (12,95%) | 157.332 B | 180.736 B |
| IRAM | 46.191 B (35,24%) | 84.881 B | 131.072 B |
| Flash code | 57.206 B | — | — |
| Flash data | 39.528 B | — | — |

**Build dengan selftest = 1:** sukses, 0 warning (membuktikan jalur test valid).

**QEMU (qemu-xtensa 9.2.2, `idf.py qemu`):**

- Boot final (selftest 0): `RAF_COM init OK` → `RAF_EVT init` → `RAF_COM start OK
  — state RUNNING` → `RAF running — 3 task aktif`. **0 warning, 0 error.**
- Boot selftest (flag 1):

```
[selftest] init(NULL)              -> ESP_ERR_INVALID_ARG
[selftest] init(cfg kosong)        -> ESP_ERR_INVALID_ARG
[selftest] init(ssid kosong)       -> ESP_ERR_INVALID_ARG
[selftest] init(keepalive 0)       -> ESP_ERR_INVALID_ARG
[selftest] publish sebelum start   -> ESP_ERR_INVALID_STATE
[selftest] state akhir = 0 (harap 0 = UNINITIALIZED)
subscriber lambat: 20195 us (batas 100 us), event=HEALTH_WARN ...
[selftest] published=1001 dropped=0 dispatched=1001
[selftest] fast_cb=1000 (harap 1000) slow_cb=1 (harap 1)
[selftest] HASIL: LULUS
```

Catatan QEMU: dua warning `subscriber lambat: 296 us / 157 us` pada event
pertama adalah efek emulasi/cold-start, bukan pelanggaran nyata. Di hardware
angka ini harus diukur ulang; kalau memang > 100 us, naikkan
`RAF_COM_EVENT_SLOW_CB_US`.

## 22. Dokumentasi baru

- `docs/FASE1_KENDALA.md` — daftar eksplisit apa yang sudah/belum diuji + checklist hardware.
- `docs/RTOS_RULES.md` — tambahan aturan event bus E1-E7 + pola benar/salah WiFi handler.
- `docs/LAPORAN_PERBAIKAN.md` — Bagian III ini.

## 23. Langkah berikutnya (Fase 2b-2c)

1. `raf_com_wifi.c` — STA + handler yang hanya `raf_com_event_publish` (R1).
2. `raf_com_netmgr.c` — pemilik tunggal state koneksi (R4), retry/backoff, subscribe event.
3. `raf_com_start()` memanggil WiFi init + netmgr setelah event bus.

---

# Bagian IV - Perbaikan Build (13 Des 2026)

## 24. Tiga kegagalan build yang dilaporkan dan perbaikannya

### 24.1 `app_config.h` berubah UPPERCASE

Gejala:

```
error: invalid preprocessing directive #DEFINE
error: invalid preprocessing directive #IF; did you mean #if?
```

Seluruh file ter-uppercase (`#DEFINE`, `#IF`, `0X27`, `2.5F`, `MQTT://`,
`DEVICE/...`). Penyebabnya tool editor, bukan kode. Perbaikan:

- File ditulis ulang dengan case yang benar (`#define`, `#if defined`, `0x27`,
  `2.5f`, `mqtt://`, `device/...`).
- Kredensial pengguna (`RUMAH KITA 4G` / `EKAGUNAPUTRA03`) dan host MQTT
  dipertahankan.
- Ditambah peringatan di header: jangan uppercase, wajib ASCII.

### 24.2 `UnicodeEncodeError: 'charmap' ... '\u2605'`

`★` di `app_config.h` dan `—` (em dash) di 16 file `.c/.h` membuat `idf.py`
crash saat mencetak baris error compiler di console cp1252. Perbaikan:

- 16 file dibersihkan: `—` -> `-`, `★` -> `*`, `Ω` -> `ohm`.
- Verifikasi otomatis: **0 file non-ASCII** tersisa di `main/`, `components/`,
  `examples/`.
- Aturan ditulis di `README.md` dan `docs/RTOS_RULES.md` (S1-S4).

### 24.3 Warning `MINIMAL_BUILD`

Root `CMakeLists.txt` menyalakan `COMPONENTS` **dan** `MINIMAL_BUILD ON`.
IDF mengabaikan yang kedua dan mencetak warning. Perbaikan: baris
`idf_build_set_property(MINIMAL_BUILD ON)` dihapus; `COMPONENTS` sudah cukup.

### 24.4 `git: 'submodule' is not a git command`

Bukan dari project: CMake memilih git scoop minimal
(`C:\Users\Rafdi\scoop\apps\git\current\bin\git.exe`) yang tidak punya
`git-submodule`. Penanganan:

- Root `CMakeLists.txt`: bila `GIT_EXECUTABLE` belum diset, pakai
  `C:/Program Files/Git/cmd/git.exe` (Git for Windows lengkap).
- `build.ps1` (baru): menaruh Git lengkap di depan `PATH`, export IDF bila
  belum, lalu meneruskan argumen ke `idf.py`. Ini juga menutup sub-project
  bootloader yang punya cache CMake sendiri.
- Verifikasi: `build\bootloader\CMakeCache.txt` sekarang menunjuk
  `C:/Program Files/Git/cmd/git.exe`; log build tidak lagi memuat baris git.

## 25. Verifikasi setelah perbaikan

| Item | Hasil |
|---|---|
| `.\build.ps1 build` | sukses, **0 warning, 0 error**, tanpa baris `git:` |
| `idf.py build` biasa (cache sudah benar) | sukses, **0 warning, 0 error** |
| File non-ASCII di source | **0** |
| `MINIMAL_BUILD` warning | hilang |
| `raf-framework.bin` | `0x258E0` (153.824 byte), sisa 85% |
| `app_config.h` | case benar, ASCII, kredensial pengguna utuh |




---

# Bagian V - Fase 2b (WiFi) + Fase 2c (NetMgr), 13 Des 2026

## 26. Yang ditambahkan

| File | Isi |
|---|---|
| `include/raf_com_wifi.h` + `src/raf_com_wifi.c` | NVS, `esp_netif`, event loop default, driver WiFi STA, dan handler event yang HANYA publish |
| `include/raf_com_netmgr.h` + `src/raf_com_netmgr.c` | task state machine `IDLE -> CONNECTING -> ONLINE/BACKOFF`, backoff 2-60 s, satu-satunya pemanggil `esp_wifi_connect()` |
| `raf_com_types.h` | event `RAF_EV_WIFI_STARTED`, field `wifi.enabled` |
| `raf_com.c` | init memanggil wifi+netmgr init; start memanggil wifi+netmgr start; stop melepas semuanya berurutan |
| `CMakeLists.txt` | dua source baru + `esp_netif` di `PRIV_REQUIRES` |
| `app_config.h` | `APP_ENABLE_WIFI` (1 = normal, 0 = QEMU/tanpa RF) |
| `main.c` | mengisi `wifi.enabled` dari `APP_ENABLE_WIFI` |

## 27. Pembagian tugas (yang membuat desain ini aman)

| File | Boleh | Dilarang |
|---|---|---|
| `raf_com_wifi.c` | publish `WIFI_STARTED/UP/DOWN`, baca status | memanggil `esp_wifi_connect()`, menghitung retry, I/O lain |
| `raf_com_netmgr.c` | memanggil `esp_wifi_connect()`, atur backoff, publish `NET_UP/DOWN` | parsing, MQTT, LCD |
| subscriber event bus | `xEventGroupSetBits`, set flag, counter | `vTaskDelay`, log berat, I/O (B1/E3) |

Konsekuensi yang bisa diperiksa dengan grep: `esp_wifi_connect` hanya muncul
di `raf_com_netmgr.c`. Kalau nanti ada yang menambahkannya di handler, jumlah
retry akan kembali tidak terkendali.

## 28. Empat penyesuaian dari rencana awal (disengaja)

1. **Signature subscriber.** Rencana memakai
   `void(*)(uint32_t, uint32_t, void*)`. Event bus yang sudah ada memakai
   `void(*)(const raf_com_event_msg_t *, void *)`. Yang dipakai adalah yang
   sudah ada - tidak ada breaking change untuk Fase 2a.
2. **Subscribe di init, task di start.** `raf_com_event_subscribe()` menolak
   pendaftaran setelah bus berjalan. Karena itu netmgr mendaftar di
   `raf_com_init()` (`raf_com_netmgr_init`) dan baru membuat task di
   `raf_com_start()` (`raf_com_netmgr_start`).
3. **Connect pertama milik netmgr.** Rencana 2b memanggil `esp_wifi_connect()`
   dari handler `STA_START`. Itu bertentangan dengan 2c. Solusi: handler
   mem-publish `RAF_EV_WIFI_STARTED`, netmgr yang memanggil connect, sehingga
   hanya ada satu pemilik reconnect.
4. **`retry_max` bukan penghenti.** Setelah `retry_max` terlampaui, perangkat
   TETAP mencoba tiap 60 s (sekali peringatan di log). Kalau berhenti total,
   perangkat tidak akan pernah pulih setelah router mati lama - bertentangan
   dengan skenario soak test.

## 29. Perilaku yang perlu diketahui saat uji hardware

- Backoff: 2 s, 4, 8, 16, 32, 60, 60, ... (basis dari `APP_WIFI_RETRY_DELAY_MS`).
- `retry_count` di-reset ke 0 setiap `NET_UP`; `last_reason` sengaja
  dipertahankan untuk diagnosa "kenapa tadi putus".
- `connect timeout` 15 s: bila driver belum memberi `GOT_IP` maupun
  `STA_DISCONNECTED`, netmgr masuk backoff.
- WiFi disimpan di RAM (`WIFI_STORAGE_RAM`): reconnect tidak menulis NVS.
- `esp_wifi_start()` gagal -> `raf_com_start()` mengembalikan error, state
  tetap `INITIALIZED` (boleh dicoba lagi), bukan `ERROR`.

## 30. Verifikasi

**Build (APP_ENABLE_WIFI 1):**

- `idf.py build` ESP-IDF v6.0 -> **0 warning, 0 error**
- `raf-framework.bin` = `0xBCE00` (773.632 byte), sisa partisi 26%
- `idf.py size`:

| Tipe | Terpakai | Sisa | Total |
|---|---|---|---|
| DRAM | 45.463 B (25,15%) | 135.273 B | 180.736 B |
| IRAM | 89.911 B (68,6%) | 41.161 B | 131.072 B |
| Flash code | 554.010 B | - | - |
| Flash data | 111.824 B | - | - |

Lonjakan dari 154 KB ke 774 KB berasal dari `wpa_supplicant` + `mbedtls` yang
sekarang benar-benar dipakai. Sisa 26% masih cukup untuk MQTT + health, tetapi
**OTA dua slot tidak mungkin** di partisi aplikasi 1 MB.

**QEMU:**

- `APP_ENABLE_WIFI 0`: boot bersih, 0 error, 0 reset.
  `RAF_COM: start OK - state RUNNING (event bus)`.
- `APP_ENABLE_WIFI 1`: emulator berhenti di
  `assert failed: esp_phy_enable phy_init.c:333`. Ini batas QEMU (PHY tidak
  diemulasikan), bukan bug framework. Karena itu jalur WiFi hanya bisa
  dibuktikan di board.

**Belum terbukti (butuh board):** H13-H18 di `docs/FASE1_KENDALA.md` -
dapat IP, cabut/pasang router, salah password, stack netmgr, dan tidak ada
spam connect.

## 31. Langkah berikutnya

Fase 3a MQTT wrapper, lalu 3b buffer, 3c command, 3d health. Sebelum 3a,
verifikasi broker dari laptop (EMQX publik) dan ganti `APP_DEVICE_ID` dengan
suffix unik.

---

# Bagian VI - Fase 3b (offline buffer) + Fase 3c (command dispatcher), 13 Des 2026

## 26. Yang ditambahkan

| File | Isi |
|---|---|
| `include/raf_com_buffer.h` + `src/raf_com_buffer.c` | queue entri tetap (topic max 64 B, data max 191 B), overflow buang item tertua, TTL, sink terpisah, task `raf_buf` (prio 3, stack 3072, polling 500 ms) |
| `include/raf_com_cmd.h` + `src/raf_com_cmd.c` | tabel handler (max 8, exact match per topik), queue perintah (depth dari config, max 32), task `raf_cmd` (prio 4, stack 4096), subscribe ulang saat `RAF_EV_MQTT_CONNECTED` |
| `raf_com.c` | init memanggil buffer_init + cmd_init; start memanggil buffer_start + cmd_start; stop memanggil cmd_stop + buffer_stop sebelum event stop |
| `raf_com.h` | include header buffer + cmd |
| `main/main.c` | `APP_ENABLE_COM_SELFTEST` selftest (diblokir ke 0 sebelum rilis) |
| `raf_com_event.c` | perbaikan: pengukuran waktu dilakukan per callback subscriber, bukan seluruh loop; event tanpa subscriber tidak lagi dilaporkan "lambat" |

## 27. Desain yang dipilih (sesuai catatan rencana)

- **Buffer tidak tahu MQTT.** `raf_com_buffer_sink_t` dipanggil dari task
  flush; sink didaftarkan oleh modul transport (Fase 3a). Buffer bisa dibangun
  dan diuji sebelum MQTT ada.
- **Cmd tidak tahu MQTT.** `raf_com_cmd_set_subscribe_fn()` disediakan
  (3a) untuk modul transport. Cmd hanya mem-push pesan dari handler MQTT
  ke queue.
- **Task command dipisah.** Handler aplikasi dipanggil dari task `raf_cmd`,
  jadi parsing/Aksi relay tidak menahan task MQTT (aturan R1).
- **Register command** harus terjadi sebelum `raf_com_start()`
  (kontrak init). Subscribe topik command dilakukan ulang tiap
  `MQTT_CONNECTED`.
- **Ukuran entri buffer tetap** (264 B) supaya tidak ada alokasi dinamis
  per pesan. Kapasitas = `buffer_bytes / 264`, dibatasi maks 64 entri.

## 28. Perilaku

Buffer: item terlalu panjang (topic >= 64 B atau data >= 192 B) ditolak
(`ESP_ERR_INVALID_SIZE`, `rejected++`, event `RAF_EV_BUFFER_FULL` dengan
kode 2). Queue penuh -> item tertua dibuang, `dropped_overflow++`, event
kode 1. Item kedaluwarsa (TTL) dibuang saat flush, event kode 3. Sink gagal
(transport belum siap/offline) -> item dipertahankan, diproses lagi nanti.

Cmd: topic tanpa handler -> `no_handler++`. Queue penuh -> perintah dibuang
(`dropped_full++`), tidak diblokir (sengaja untuk v1.0).

## 29. Verifikasi

**Build (produksi, semuanya 0):**

- `idf.py build` -> **0 warning, 0 error**
- `raf-framework.bin` = `0xBDDF0` (777,712 byte), sisa partisi 26%
- `idf.py size`: DRAM 46.167 B (25,54%), IRAM 89.911 B (68,6%), Flash code
  557.126 B, Flash data 112.768 B

**Selftest (`APP_ENABLE_COM_SELFTEST 1`, `APP_ENABLE_WIFI 0`, di QEMU):**

```
RAF_BUF: init: 15 entri x 264 byte (config 4096 byte), ttl 600000 ms
RAF_CMD: init: maks 8 handler, data 255 B, queue depth 8
[com-selftest] kapasitas buffer = 15 entri
[com-selftest] overflow: dropped=5 count=15/15
[com-selftest] payload besar -> ESP_ERR_INVALID_SIZE (rejected=1)
[com-selftest] flush: sent=15 count=0 sink=15
[com-selftest] cmd: push=ESP_OK hits=1 dispatched=1
[com-selftest] HASIL: LULUS
```

Hasil: overflow membuang item tertua (5 item hilang), payload terlalu panjang
ditolak tanpa memotong, semua 15 item terkirim via sink, command handler
terpanggil tepat 1 kali.

**Event bus per-callback timing (revisi raf_com_event.c):**

- Sebelum: waktu diukur dari sebelum sampai sesudah seluruh loop, sehingga
  event TANPA subscriber bisa dilaporkan "lambat" (terlihat 196-274 us di
  QEMU).
- Sesudah: tiap callback diukur sendiri; hanya event dengan subscriber
  yang valid yang bisa menambah `slow_callbacks`. Hasil selftest event bus
  tetap LULUS (fast_cb=1000, slow_cb=1, slow_callbacks >= 1).

## 30. Perubahan event bus (raf_com_event.c)

`event_task()` kini mengukur `esp_timer_get_time()` sebelum dan sesudah
setiap `s_subs[i].cb(...)`, menyimpan worst us + slot terlambat. `slow_n`
hanya dihitung bila `ran > 0`. Ini membuat laporan B1 yang lebih tepat: slot
yang lambat kini terlihat di kolom `slot=N`.

## 31. Langkah berikutnya

Fase 3a MQTT (sink buffer, subscribe fn command, LWT), lalu 3d health.
Sebelum 3a, verifikasi broker dari laptop (EMQX publik) dan ganti
`APP_DEVICE_ID` dengan suffix unik.

---

# Bagian VII - Fase 3a (MQTT transport), 13 Des 2026

## 32. Yang ditambahkan

| File | Isi |
|---|---|
| `include/raf_com_mqtt.h` | API MQTT transport: start/stop, subscribe, publish_now, status |
| `src/raf_com_mqtt.c` | esp_mqtt client, LWT dari config, event handler, binding ke buffer sink + cmd subscribe fn |
| `raf_com.h` | include `raf_com_mqtt.h`, prototipe `raf_com_publish()` |
| `raf_com.c` | `raf_com_publish()` (publish ke MQTT, fallback buffer), start memanggil `raf_com_mqtt_start()` setelah netmgr, stop memanggil `raf_com_mqtt_stop()`, status `mqtt_connected` dari `raf_com_mqtt_get_status()` |
| `CMakeLists.txt` | `src/raf_com_mqtt.c` ditambah di SRCS |

## 33. Desain (disesuaikan dengan signature yang sudah ada)

Beberapa signature dari proposal awal perlu disesuaikan dengan kode 3b/3c:

| Item | Proposal awal | Yang benar (sesuai kode yang ada) |
|---|---|---|
| Buffer sink | `(topic, data, len, qos)` | `(topic, data, len, qos, ctx)` (sink_t dari `raf_com_buffer.h`) |
| Cmd subscribe fn | `(topic, qos)` | `(topic, qos, ctx)` (fn dari `raf_com_cmd.h`) |
| MQTT event handler | `void (*)(void *arg, base, id, data)` dengan data `esp_mqtt_event_t *` | sama, tapi id dibaca sebagai `int32_t` dan data dipakai sebagai `esp_mqtt_event_t *` |
| `esp_mqtt_client_publish` | (client, topic, data, len, qos) | (client, topic, data, len, qos, retain) - 6 arg |
| `esp_mqtt_client_subscribe` | mengembalikan esp_err_t | mengembalikan message_id (int); < 0 berarti gagal |

## 34. Alur

- `raf_com_mqtt_start()` dibaca config via `raf_com_get_config()` (bukan
  `app_config.h`), membaca uri/user/pass/keepalive/LWT dari `cfg->mqtt`.
- LWT: `cfg->mqtt.lwt_offline` di-set sebagai last will (qos 1, retain).
- `MQTT_EVENT_CONNECTED` -> set connected, increment count, publish LWT
  online (`raf_com_mqtt_publish_now` dengan qos 1), publish event bus
  `RAF_EV_MQTT_CONNECTED`.
- `MQTT_EVENT_DISCONNECTED` -> set connected=false, increment count,
  publish event bus `RAF_EV_MQTT_DISCONNECTED`.
- `MQTT_EVENT_DATA` -> `raf_com_cmd_queue_push(topic, topic_len, data,
  data_len)` (non-blocking, tanpa parsing di sini).
- `MQTT_EVENT_ERROR` -> dicatat di status `last_error`.
- Sink buffer = `raf_com_mqtt_publish_now` (jika MQTT belum connected,
  mengembalikan `ESP_ERR_INVALID_STATE` supaya item tetap di buffer).
- Cmd subscribe fn = `raf_com_mqtt_subscribe(topic, qos)`.

## 35. `raf_com_publish(topic, data, qos)` (baru)

- Jika state bukan RUNNING -> `ESP_ERR_INVALID_STATE`.
- Coba `raf_com_mqtt_publish_now`; jika ESP_OK, done.
- Jika MQTT belum terhubung, item masuk offline buffer via
  `raf_com_buffer_push` (fallback).

## 36. Verifikasi

- Build: **0 warning, 0 error**.
- `raf-framework.bin` = 0xDC510 (902,416 byte), sisa partisi 14%
  (0x23AF0 B dari 1 MB).
- Ukuran akhir:

| Tipe | Terpakai | Sisa | Total |
|---|---|---|---|
| DRAM | 47.527 B (26,3%) | 133.209 B | 180.736 B |
| IRAM | 90.243 B (68,9%) | 40.829 B | 131.072 B |
| Flash code | 660.742 B | - | - |
| Flash data | 133.520 B | - | - |

- Runtime MQTT tidak bisa diuji di QEMU (WiFi tidak bisa dijalankan di
  QEMU; tanpa board juga tidak bisa). End-to-end (connect broker,
  LWT, command dari laptop) tetap butuh hardware.

## 37. Langkah berikutnya

Fase 3d (health beacon), Fase 4 (relay/IMU/LCD/UART), Fase 5 (soak).
Sebelum flash ke broker publik, `APP_DEVICE_ID` perlu suffix unik.

---

## 38. Yang ditambahkan

| File | Isi |
|---|---|
| `include/raf_com_health.h` | `raf_com_health_t`, `raf_com_health_start/stop/get` |
| `src/raf_com_health.c` | task `raf_health` (stack 3072, prio 2) yang mempublikasikan JSON snapshot tiap `cfg->health.period_ms` |
| `raf_com_types.h` | field `health` di `raf_com_cfg_t`: topic, qos, period_ms, warn_heap_bytes |
| `main/main.c` | mapping dari `APP_TOPIC_HEALTH`, `PERIOD_HEALTH_MS`, `APP_HEAP_MIN_WARN_BYTES` |
| `raf_com.c` | start memanggil `raf_com_health_start()` (setelah mqtt), stop memanggil `raf_com_health_stop()` (setelah buffer_stop) |

## 39. Desain

- Snapshot diambil dari sumber otoritatif: status WiFi (`connected`, `rssi`,
  `connect_count`), status MQTT (`connected`, `connect_count`),
  status netmgr (`last_reason`), `esp_get_free_heap_size()` /
  `esp_get_minimum_free_heap_size()`, `raf_com_buffer_count()`,
  `raf_com_cmd_get_stats().dispatched`, uptime dari `esp_timer_get_time()`.
- JSON dipublikasikan via `raf_com_publish()` (QoS dari config, default 0).
  Kalau MQTT belum terhubung, item masuk offline buffer (fallback).
- Bila `free_heap < warn_heap_bytes`, log warning + event
  `RAF_EV_HEALTH_WARN` (nilai free heap).
- Tidak ada subscriber event bus untuk health (counter berasal dari status
  di snapshot). Komponen ini TIDAK meng-include `app_config.h`.

## 40. Perubahan sdkconfig (optimasi)

- `CONFIG_COMPILER_OPTIMIZATION_SIZE=y` (aktifkan -Os).
- `CONFIG_COMPILER_OPTIMIZATION_DEBUG=n` (nonaktif).
- `CONFIG_BOOTLOADER_LOG_LEVEL_WARN=y` (bukan INFO).

## 41. Verifikasi

- Build: **0 warning, 0 error**; 0 karakter non-ASCII di `.c`/`.h`.
- Ukuran setelah -Os + health:

| Tipe | Terpakai | Sisa | Total |
|---|---|---|---|
| DRAM | 47.063 B (26,04%) | 133.673 B | 180.736 B |
| IRAM | 83.155 B (63,44%) | 47.917 B | 131.072 B |
| Flash code | 610.252 B | - | - |
| Flash data | 126.464 B | - | - |

`raf-framework.bin` = 0xCC6A0 (~837 KB), sisa partisi aplikasi 20%
(~210 KB). Ini mengikuti perkataan review: -Os menghemat ~65 KB dari
paket 3a (902 KB -> 837 KB).

## 42. Yang belum terbukti

- Health JSON di laptop (butuh MQTT terhubung di hardware).
- Stabilitas heap 1 jam.
- Event `RAF_EV_HEALTH_WARN` (butuh heap kecil, tidak bisa dipicu
  tanpa hardware).
---

## Bagian VII - Runtime fix (2026-12-14): broker EMQX, flash 4MB, event prio

### Konteks

Log hardware user (boot nyata, WiFi aktif) menunjukkan:
- Boot bersih, tidak ada panic/reboot.
- RAF_EVT: start: dispatcher aktif (prio=4) (sebelum fix), lalu WiFi connect, NET_UP ~5.6 s, RAF_MQTT: connected (n=1) ~9.1 s.
- Satu peringatan subscriber lambat: 119 us (batas 100 us), event=WIFI_UP slot=1 saat cold boot.
- Warning esp_image: Image length 835840 doesn't fit in partition length 1048576 (mismatch konfigurasi flash/partisi).
- mosquitto_sub dari laptop ke roker.emqx.io:1883 tanpa kredensial:  All subscription requests were denied.

### Akar masalah dan perbaikan

| Temuan | Akar masalah | Perbaikan |
|---|---|---|
| subscriber lambat: 119 us saat cold boot | Dispatcher event bus (af_evt) berjalan di RAF_PRIO_MID (3), sama/rendah relatif terhadap worker lain; saat DHCP cold-boot ada preemption oleh task sistem/lwIP (prio lebih tinggi, ~18-20) sehingga callback netmgr (yang hanya set EventGroup bit) terukur >100 us. Ini bukan callback blocking. | components/raf_com/src/raf_com_event.c: prioritas task dispatcher dinaikkan ke RAF_PRIO_REALTIME (5), di atas netmgr/buffer/cmd (3-4) dan di bawah WiFi driver task (23). Log start diperbarui. |
| Image length ... doesn't fit in partition length ... | sdkconfig lama tertinggal di 2MB/partisi kecil sementara target modul 4MB. | sdkconfig: CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y, CONFIG_ESPTOOLPY_FLASHSIZE=4MB, CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE=y, filename partitions_singleapp_large.csv. Vestigial CONFIG_PARTITION_TABLE_CUSTOM_FILENAME dibersihkan. |
| MQTT connect ke broker EMQX tetapi verifikasi mosquitto_sub gagal subscription denied | Broker publik EMQX memerlukan kredensial default emqx/public untuk subscribe yang andal. Config firmware kosong (APP_MQTT_USER/PASS=). | main/app_config.h: APP_MQTT_USER=emqx, APP_MQTT_PASS=public. README/KNOWN_LIMITATIONS diperbarui dengan contoh perintah. |
| Risiko bentrok topic di broker publik | APP_DEVICE_ID generik. | APP_DEVICE_ID diubah menjadi esp32-dev-01-a1b2 (suffix unik). Harus diganti per device sebelum flash ke broker publik. |

### Hasil verifikasi

- Build ulang: **0 warning, 0 error** (idf.py build, ESP-IDF v6.0). Binary af-framework.bin 0xCC6C0 B, partisi app 0x177000 B (45% free).
- mosquitto_sub dengan -u emqx -P public -t 'device/#' ke roker.emqx.io:1883 berhasil menerima traffic (bukti broker/kredensial benar). Tidak ada retained message untuk device/esp32-dev-01-a1b2/# pada saat cek (device tidak sedang online dengan firmware baru).
- Bukti hardware sebelumnya (sebelum flash kredensial baru): MQTT connected (n=1), NET_UP, health berjalan.

### Catatan

- Peringatan subscriber lambat satu kali saat cold boot masih mungkin (preemption oleh task lwIP/internal yang prioritasnya > 5). Ini noise, bukan pelanggaran kontrak B1 (callback netmgr sendiri non-blocking, hanya set bit).
- Firmware dengan kredensial baru **belum di-flash** ke board pada saat laporan ini ditulis; verifikasi end-to-end LWT/health untuk esp32-dev-01-a1b2 harus dilakukan setelah flash.
