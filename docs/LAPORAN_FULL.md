# Laporan Full - RAF Framework (seluruh langkah yang dilakukan)

Tanggal: 2026-12-14 (update runtime)
Status akhir: Fase 1 selesai, Fase 2a (event bus), 2b (WiFi), 2c (netmgr),
Fase 3b (offline buffer), 3c (command dispatcher), 3a (MQTT transport), 3d (health)
selesai, build hijau, dan boot hardware awal terverifikasi (WiFi+NET_UP+MQTT connected).
Fase 4 (modul hardware), Fase 5 (soak) dan Fase 6 (HTTP/OTA) masih menunggu.

---

## 1. Prinsip yang memandu semua langkah

- Satu file konfigurasi: `main/app_config.h`. Framework (components/raf_*)
  tidak boleh meng-include file ini.
- File `.c`/`.h` ASCII murni (tanpa em dash, bintang, omega, mu, panah).
  Preprocessor harus huruf kecil (`#define`, `#if`).
- Explicit `SRCS` di CMake per komponen (tanpa glob `SRC_DIRS`).
- Aturan RTOS yang mengikat: tidak ada blocking di event handler, bounded
  queues, non-blocking publish, netmgr sebagai satu-satunya pemanggil
  `esp_wifi_connect()`, tidak ada task priority > 23, stack >= 30% headroom,
  health check heap, tidak ada mutex dipegang terlalu lama.
- Event bus (B1): satu queue + satu consumer, callback subscriber harus
  < 100 us, hanya boleh set flag / `xQueueSend` timeout 0 / counter.
- Publish/subscribe/command push mengembalikan `ESP_ERR_INVALID_STATE`
  kecuali state `RUNNING`.
- `raf_com_stop()` independen dari `raf_stop()`; STOPPED terminal di v1.0.

## 2. Fase 0 - backup

- Backup awal disimpan di `backup/Project_ESP_v0.9_stable.zip`.
- Kode legacy `raf_com` dipindah ke `legacy/raf_com_legacy/` dan tidak lagi
  dibuild (hanya sebagai referensi).

## 3. Fase 1 - config tunggal, lifecycle raf_com, kontrak state

File utama:

- `main/app_config.h` - satu file konfigurasi (kredensial, topic, pin,
  flag build).
- `components/raf_com/src/raf_com.c` - init (validasi config, simpan config,
  inisialisasi event bus), start (menyalakan event bus, WiFi, netmgr,
  buffer, cmd), stop (berurutan), status snapshot, `raf_com_get_state()`,
  `raf_com_get_config()` (const pointer) dan `raf_com_get_config_copy()`.
- `components/raf_com/include/raf_com_types.h` - state contract
  (UNINITIALIZED -> INITIALIZED -> RUNNING -> STOPPED, STOPPED terminal),
  event enum, `raf_com_cfg_t`.
- `components/raf_com/include/raf_com_event.h` - event bus (queue 64,
  recent 256, max subscriber 16), subscribe hanya sebelum start.

Perbaikan penting dari review:

- Konstitusi state: config tidak valid tidak mengubah state
  (tetap UNINITIALIZED, boleh dicoba lagi).
- `raf_com_get_config()` const, `raf_com_get_config_copy()` untuk salinan.
- Mutex tidak di-destroy di `raf_com_stop()`.
- `main/app_config.h` ditulis ulang: case benar, ASCII, kredensial utuh.
- 16 file .c/.h di-clean menjadi ASCII murni (verifikasi: 0 karakter non-ASCII).
- `MINIMAL_BUILD` warning dihapus.
- Git submodule noise diperbaiki lewat `GIT_EXECUTABLE` di root `CMakeLists.txt`
  dan `build.ps1`.
- Tag awal: `v1.0-fase1`, `v1.0-fase1.1`.

## 4. Fase 2a - event bus

File: `components/raf_com/src/raf_com_event.c`,
`components/raf_com/include/raf_com_event.h`.

Isi:

- Queue 64 entri, recent ring 256, max subscriber 16.
- Publish non-blocking dari task/kita (ISR untuk wifi/netmgr handler);
  hanya publish ketika bus RUNNING.
- Subscriber callback signature: `void (*)(const raf_com_event_msg_t *, void *)`
  (penyesuaian dari rencana, bukan `(uint32_t, uint32_t, void*)`).
- Deteksi callback lambat: batas 100 us.
- Statistik (published, dropped, dispatched, slow_callbacks, queue_high_water)
  dan dump recent.
- Selftest `APP_ENABLE_EVENT_SELFTEST 1`: 1000 event/detik tanpa drop,
  fast_cb=1000, slow_cb=1, HASIL: LULUS di QEMU.

## 5. Fase 2b - WiFi STA (raf_com_wifi)

File: `components/raf_com/src/raf_com_wifi.c`,
`components/raf_com/include/raf_com_wifi.h`.

Isi:

- NVS (`nvs_flash_init` dengan erase + retry bila partisi rusak),
  `esp_netif`, default event loop, `esp_netif_create_default_wifi_sta`,
  `esp_wifi_init`, konfigurasi STA (SSID/password divalidasi 32/64 byte),
  `WIFI_STORAGE_RAM` supaya reconnect tidak menulis NVS.
- Handler event hanya **publish**: `WIFI_STARTED`, `WIFI_UP` (GOT_IP),
  `WIFI_DOWN` (reason). **Tidak ada satu pun `esp_wifi_connect()` di file ini**
  (dicek dengan grep; satu-satunya pemanggil ada di `raf_com_netmgr.c`).
- Status: connected, rssi, jumlah connect/disconnect, last_disconnect_reason.
- `APP_ENABLE_WIFI` (1 = aktif, 0 = QEMU/tanpa RF, driver tidak di-init),
  `APP_BOARD_WROVER` untuk pin PSRAM (LCD pindah 21/22).

## 6. Fase 2c - netmgr (raf_com_netmgr)

File: `components/raf_com/src/raf_com_netmgr.c`,
`components/raf_com/include/raf_com_netmgr.h`.

Isi:

- Subscriber hanya `xEventGroupSetBits()` (jauh di bawah 100 us, B1/E3).
- State machine: IDLE -> CONNECTING -> ONLINE / BACKOFF.
- Backoff: 2, 4, 8, 16, 32, 60, 60, ... detik (berasal dari
  `APP_WIFI_RETRY_DELAY_MS`); `retry_max` hanya memicu satu warning,
  perangkat TETAP mencoba tiap 60 s (agar pulih setelah outage panjang).
- Koneksi pertama milik netmgr; timeout connect 15 s.
- Publish `NET_UP`/`NET_DOWN` dari task (bukan dari callback event).
- `raf_com_netmgr_is_online()`, `raf_com_netmgr_get_status()`.
- Subscribe netmgr didaftarkan di `raf_com_init()` (harus sebelum event bus
  berjalan).

Desain yang disengaja (dari rencana):

1. Signature subscriber memakai yang sudah ada
   (`void (*)(const raf_com_event_msg_t *, void *)`).
2. Subscribe di init, task di start.
3. Event baru `RAF_EV_WIFI_STARTED` supaya handler WiFi tidak memanggil
   `esp_wifi_connect()`.
4. `retry_max` bukan penghentian total.

## 7. Fase 3b - offline buffer

File: `components/raf_com/src/raf_com_buffer.c`,
`components/raf_com/include/raf_com_buffer.h`.

Isi:

- Queue entri tetap (264 B/entri), kapasitas = `buffer_bytes / 264`
  (dari config 4096 B -> 15 entri).
- `raf_com_buffer_push()` non-blocking: item terlalu panjang ditolak
  (`ESP_ERR_INVALID_SIZE`, `rejected++`, event BUFFER_FULL kode 2);
  queue penuh -> item tertua dibuang (`dropped_overflow++`, kode 1).
- TTL: item kedaluwarsa dibuang saat flush (`dropped_ttl++`, kode 3).
- Task `raf_buf` (prio 3, stack 3072, polling 500 ms) memanggil sink
  transport; sink gagal -> item dipertahankan dan dicoba lagi nanti.
- Sink ditandai lewat `raf_com_buffer_set_sink()`; buffer tidak tahu MQTT.

## 8. Fase 3c - command dispatcher

File: `components/raf_com/src/raf_com_cmd.c`,
`components/raf_com/include/raf_com_cmd.h`.

Isi:

- Tabel handler (max 8, exact match per topik), `raf_com_cmd_register()`
  hanya sebelum start.
- Queue perintah (depth dari config `cmd_queue_depth`, di cap 32), push
  non-blocking dari handler MQTT; queue penuk -> perintah dibuang
  (`dropped_full++`).
- Task `raf_cmd` (prio 4, stack 4096) menjalankan handler; publish
  `RAF_EV_CMD_RECEIVED` setelah handler dipanggil.
- Subscribe topik command diulang saat `RAF_EV_MQTT_CONNECTED`
  (`subscribe_all()`), memakai fungsi transport yang disediakan
  (`raf_com_cmd_set_subscribe_fn()` - untuk 3a).
- Statistik: received, dispatched, no_handler, dropped_full, rejected.

## 9. Perbaikan event bus: pengukuran timing per callback

Sebelum: durasi diukur dari sebelum sampai sesudah seluruh loop, sehingga
event tanpa subscriber bisa dilaporkan "lambat" (terlihat 196-274 us di
QEMU).

Sesudah: tiap callback diukur sendiri (esp_timer_get_time sebelum/sesudah
`cb`); hanya event dengan subscriber yang valid yang menambah
`slow_callbacks`; kolom `slot=N` menunjuk slot terlamat.

## 10. Verifikasi

### Build

- `idf.py build` -> **0 warning, 0 error** (semua fase, termasuk produksi).
- File `.c`/`.h`: **0 karakter non-ASCII**.
- `esp_wifi_connect()` hanya ada di `raf_com_netmgr.c` (satu-satunya pemanggil).

Ukuran binary / partisi:

| Tahap | bin | DRAM | IRAM | Flash code | Flash data |
|---|---|---|---|---|---|
| Fase 1 | 0x258E0 (153,824 B) | 23,404 B (12,95%) | 46,191 B (35,24%) | 57,206 B | 39,528 B |
| Fase 2b/2c (WiFi) | 0xBCE00 (773,632 B) | 45,463 B (25,15%) | 89,911 B (68,6%) | 554,010 B | 111,824 B |
| Fase 3b/3c (akhir) | 0xBDDF0 (777,712 B) | 46,167 B (25,54%) | 89,911 B (68,6%) | 557,126 B | 112,768 B |

Sisa partisi aplikasi: 26% (0x42210 B dari 1 MB). Lonjakan dari 154 KB ke
774 KB berasal dari `wpa_supplicant` + `mbedtls` yang benar-benar ter-link.

### QEMU

- QEMU (qemu-xtensa 9.2.2) dipasang di mesin ini; `idf.py qemu` berfungsi.
- **WiFi tidak bisa dijalankan di QEMU**: `esp_wifi_start()` membuat
  emulator berhenti dengan `assert failed: esp_phy_enable
  (phy_module_has_clock_bits)`. Itu batas emulasi PHY, bukan bug kode.
- Dengan `APP_ENABLE_WIFI 0`: boot bersih, 0 error, 0 reset.
  `RAF_COM: start OK - state RUNNING (event bus)` (setelah penyesuaian
  log: `start OK - state RUNNING (event bus + buffer + cmd)` ketika
  tanpa WiFi).
- Boot dengan `APP_ENABLE_WIFI 1` di QEMU tidak valid untuk verifikasi RF.

### Selftest yang lolos di QEMU

Event bus (`APP_ENABLE_EVENT_SELFTEST 1`):

```
[ selftest] published=1008 dropped=0 dispatched=1008
[ selftest] fast_cb=1000 (harap 1000) slow_cb=1 (harap 1)
[ selftest] HASIL: LULUS
```

Buffer + command (`APP_ENABLE_COM_SELFTEST 1`):

```
[com-selftest] overflow: dropped=5 count=15/15
[com-selftest] payload besar -> ESP_ERR_INVALID_SIZE (rejected=1)
[com-selftest] flush: sent=15 count=0 sink=15
[com-selftest] cmd: push=ESP_OK hits=1 dispatched=1
[com-selftest] HASIL: LULUS
```

Flags produksi dikembalikan ke `0` untuk semua `*_SELFTEST` dan
`APP_ENABLE_WIFI 1`.

## 11. File yang dibuat / diubah (raf_com)

Baru:

- `components/raf_com/include/raf_com_wifi.h`, `raf_com_netmgr.h`,
  `raf_com_buffer.h`, `raf_com_cmd.h`
- `components/raf_com/src/raf_com_wifi.c`, `raf_com_netmgr.c`,
  `raf_com_buffer.c`, `raf_com_cmd.c`

Diubah:

- `raf_com.c` (lifecycle wiring buffer + cmd, cleanup chain, status
  `buffer_count`, logging adaptif)
- `raf_com_types.h` (event `RAF_EV_WIFI_STARTED`, `wifi.enabled`,
  field `buffer` di config)
- `raf_com.h` (include header baru)
- `components/raf_com/CMakeLists.txt` (SRCS eksplisit + `esp_netif`)
- `main/app_config.h` (`APP_ENABLE_WIFI`, `APP_ENABLE_COM_SELFTEST`,
  `BUFFER_SIZE_BYTES`, `BUFFER_TTL_MS`, `CMD_QUEUE_DEPTH`)
- `main/main.c` (bridge config, registrasi command handler di awal,
  task selftest buffer+cmd di akhir)
- `components/raf_com/src/raf_com_event.c` (per-callback timing)

## 12. Dokumen

- `docs/LAPORAN_PERBAIKAN.md` - Bagian V (2b/2c) dan Bagian VI (3b/3c).
- `docs/STRUKTUR.md` - peta modul, isi `raf_com`, tugas tiap file,
  alur boot.
- `docs/FASE1_KENDALA.md` - bukti tanpa hardware + checklist H13-H23.
- `docs/RENCANA_RAF_COM.md` - status diperbarui.
- `README.md` - status komponen.
- `docs/RTOS_RULES.md` - aturan R1-R12, E1-E7, S1-S4 (sudah ada).

## 13. Git

Commits:

- `b65a909` - v1.0 fase 1+2a: config tunggal, raf_com lifecycle, event bus B1
- `fc16969` - docs: catatan QEMU + kendala TWDT idle
- `01df788` - fix(build): app_config case, ASCII source, MINIMAL_BUILD, git submodule noise + build.ps1
- `b5f7a8c` - feat(com): fase 2b WiFi STA + 2c netmgr (event-only handler, backoff 2-60s)
- `a6774cc` - feat(com): fase 3b offline buffer + 3c command dispatcher; perbaiki pengukuran timing event bus per callback

Tags:

- `v1.0-fase1`
- `v1.0-fase1.1`
- `v1.0-fase2c`
- `v1.0-fase3bc`

## 14. Yang belum terbukti (butuh board)

Checklist di `docs/FASE1_KENDALA.md` (H1-H12 hardware dasar, H13-H18 WiFi/netmgr,
H19-H23 buffer/cmd mekanisme, plus MQTT/LWT, command relais, health, modul Fase 4,
soak, OTA).

Catatan khusus:

- Jalur WiFi/netmgr belum bisa diuji di QEMU (bukan bug kode).
- Timing callback B1 dari QEMU tidak representatif (cold start 157-296 us);
  perlu pengukuran di hardware.
- MQTT broker publik EMQX (`broker.emqx.io:1883`) membutuhkan kredensial
  default `emqx` / `public` untuk subscribe dari klien (tanpa kredensial
  `mosquitto_sub` mendapat "All subscription requests were denied"). Config
  firmware sudah diisi kredensial ini.
- Flash diputuskan **4MB** + partition table `Single factory app (large)`.
  OTA 2-slot masih menunggu Fase 6 (perlu ganti partisi).
- Keputusan yang masih menggantung: WROOM vs WROVER (sebelum Fase 4 LCD),
  pull-down/up pin kritikal, TLS/broker private untuk produksi.

## 15. Langkah berikutnya

1. **Verifikasi MQTT end-to-end (setelah flash firmware baru)**:
   subscribe `device/esp32-dev-01-a1b2/#` dengan `-u emqx -P public` dan
   pastikan LWT `online 1` retained serta payload health JSON masuk.
2. **Gate hardware G6-G8**: cabut/pasang router (backoff + NET_UP lagi),
   buffer overflow/flush nyata, soak 1 jam tanpa reboot/WDT.
3. **Fase 4**: relay (GPIO 4), IMU (I2C 0x68), LCD (rekomendasi mini-driver
   HD44780/PCF8574, pin 17/16 untuk WROOM atau 22/21 untuk WROVER), UART.
4. **Fase 5**: soak 24 jam (heap stabil, stack watermark >30%).
5. **Fase 6**: HTTP diagnostic dan OTA (ganti partisi ke layout OTA 2-slot;
   flash 4MB sudah siap).

---

Laporan rinci tiap fase ada di `docs/LAPORAN_PERBAIKAN.md` (Bagian V dan
Bagian VI).
