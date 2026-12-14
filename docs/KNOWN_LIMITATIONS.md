# Known Limitations (v1.0, Fase 3d)

Tanggal pembaruan: 2026-12-14

Dokumen ini merangkum batasan yang diketahui pada kondisi kode saat ini.

## 1. Broker MQTT publik (dev only)

- Broker default: `broker.emqx.io:1883` (plain TCP, tanpa TLS).
- Broker publik EMQX memerlukan kredensial default: username `emqx`, password `public`.
  Tanpa kredensial, subscribe/publish dari klien (mis. `mosquitto_sub`) dapat ditolak
  dengan "All subscription requests were denied".
- `main/app_config.h` sudah diisi dengan kredensial default EMQX untuk dev.
- **Risiko keamanan**: broker publik, tanpa TLS, tanpa ACL per-device. Semua pesan
  pada broker publik dapat dilihat klien lain. Jangan kirim data sensitif.
- **Aksi sebelum produksi**: pindah ke broker private/self-hosted, aktifkan TLS
  (`mqtts://`), gunakan kredensial unik per device, dan batasi ACL topic.

## 2. Device ID harus unik sebelum flash ke broker publik

- `APP_DEVICE_ID` saat ini: `esp32-dev-01-a1b2` (contoh dengan suffix).
- Topic diturunkan dari `APP_DEVICE_ID` (`device/<id>/health`, `/status`, `/cmd`,
  `/ota`, LWT `/online`). Jika dua device memakai ID sama di broker publik, pesan
  dan LWT akan saling bertabrakan.
- **Aksi**: ganti suffix per device sebelum flash (mis. 4 char dari MAC).

## 3. Flash / partisi

- `sdkconfig` diset ke flash **4MB** (`CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y`) dan
  partisi **Single factory app, large** (`partitions_singleapp_large.csv`,
  app slot ~0x177000 = 1.5 MB).
- OTA 2-slot (factory + ota_0 + ota_1) **belum** diaktifkan. Keputusan flash
  4MB sudah diambil; partisi OTA ditunda sampai Fase 6.
- Pastikan modul fisik benar-benar 4MB. Jika modul 2MB, turunkan kembali
  konfigurasi flash/partisi sebelum flash.

## 4. Event bus "subscriber lambat" saat cold boot

- Dispatcher event bus (`raf_evt`) berjalan pada prioritas `RAF_PRIO_REALTIME` (5)
  agar tidak dipreempt oleh task worker (netmgr/buffer/cmd prio 3-4).
- Satu peringatan `subscriber lambat: ~119 us` masih bisa muncul sekali saat cold
  boot (sekitar window DHCP). Ini adalah preemption oleh task sistem/lwIP
  (prioritas lebih tinggi), bukan callback yang blocking. Ini dianggap noise
  cold-boot; bukan pelanggaran B1.
- Pengukuran timing definitif tetap harus dilakukan di hardware (QEMU tidak
  representatif).

## 5. Verifikasi hardware belum lengkap

- Bukti nyata yang sudah ada (log user, 2026-12-14): boot bersih, WiFi connect,
  `NET_UP` ~5.6 s, `RAF_MQTT: connected (n=1)` ~9.1 s, health publish terlihat di
  log, tidak ada size-mismatch warning.
- Yang belum dibuktikan end-to-end dari sisi subscriber laptop pada device ini:
  LWT retained `online 1` dan payload health JSON diterima untuk
  `device/esp32-dev-01-a1b2/#` setelah flash firmware dengan kredensial emqx/public.
- Gate G6-G8 (cabut/pasang router, buffer overflow/flush nyata, soak 1 jam) belum
  dijalankan.

## 6. Batasan fungsional v1.0

- Fase 4 (relay GPIO 4, IMU I2C1, LCD I2C0, UART) belum diimplementasi.
- Fase 5 (soak 24 jam, stack watermark runtime) belum dijalankan.
- Fase 6 (HTTP `/status`, `/diag/events`, OTA + rollback) belum diimplementasi.
- `raf_com_stop()` adalah terminal di v1.0 (tidak ada restart halus penuh).
- `main/app_config.h` saat ini berisi credential WiFi nyata (sudah terlanjur ada di
  riwayat git). Sebelum repo dibuka publik/di-share, rotasi password WiFi atau
  pindahkan credential ke mekanisme lokal (`sdkconfig.defaults` lokal / NVS
  provisioning) dan bersihkan riwayat git.

## 7. Tooling

- `mosquitto_sub`/`mosquitto_pub` tidak ada di PATH default; pada mesin dev ada di
  `C:\Program Files\Mosquitto\`.
- Untuk subscribe ke `broker.emqx.io` gunakan kredensial: `-u emqx -P public`.
- `idf.py` build butuh export IDF (`C:\esp\v6.0\esp-idf\export.ps1`) atau wrapper
  `.\build.ps1`.
