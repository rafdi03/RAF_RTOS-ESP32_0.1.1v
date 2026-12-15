# Panduan Pengujian Modul (TESTING)

Dokumen ini menjelaskan cara menguji modul aplikasi baik **tanpa hardware** (emulator QEMU / mock) maupun **dengan hardware** ESP32.

---

## 1. Pengujian Tanpa Hardware (QEMU + Self-Test)

QEMU (`qemu-xtensa`) dapat memverifikasi boot sequence, scheduler, event bus, offline buffer, dan command dispatcher tanpa board fisik.

1. **Matikan WiFi di `main/app_config.h`** (QEMU tidak mengemulasikan PHY RF):
   ```c
   #define APP_ENABLE_WIFI 0
   ```
2. **Aktifkan flag self-test sementara**:
   ```c
   #define APP_ENABLE_INIT_SELFTEST   1
   #define APP_ENABLE_EVENT_SELFTEST  1
   #define APP_ENABLE_COM_SELFTEST    1
   ```
3. **Build dan jalankan di QEMU**:
   ```powershell
   .\build.ps1 build
   .\build.ps1 qemu monitor
   ```
   Pastikan log mencetak `[selftest] HASIL: LULUS` untuk event bus dan buffer/command.
4. **Kembalikan `APP_ENABLE_WIFI` ke `1` dan semua `*_SELFTEST` ke `0`** sebelum flash ke hardware.

---

## 2. Pola Unit-Test / Mock untuk Modul User

Gunakan pola template di `examples/test_skeleton.c`:

- **Injection Point**: pisahkan fungsi baca sensor (I2C/SPI/ADC) dari logika pengolahan/publish dengan pointer fungsi atau `#ifdef RAF_TEST_ENV`, sehingga logika threshold, Kalman filter, dan formatting JSON bisa diuji dengan array data tiruan.
- **Simulation Hook**: sediakan fungsi helper test (mis. memanggil `mod_relay_set(true, "test")` atau `raf_com_cmd_queue_push(...)`) untuk menguji alur reaksi modul tanpa menunggu broker MQTT atau tombol fisik.

---

## 3. Verifikasi Memori & Stack

Setiap modul baru wajib melewati pemeriksaan memori berikut di hardware:

1. **Stack Headroom**: jalankan selama minimal 10 menit, lalu cek output `raf_print_stats()` atau panggil `raf_task_get_stats(id, &st)`:
   - Pastikan `st.stack_high_water` (sisa stack minimum dalam byte) **>= 30%** dari `stack_size`.
2. **Kebocoran Heap**: bandingkan `esp_get_free_heap_size()` dan `esp_get_minimum_free_heap_size()` pada menit ke-1 dan menit ke-10 (atau lewat payload topik `device/<id>/health`). Heap yang stabil menandakan tidak ada memory leak.

---

## 4. Test Matrix Minimal Sebelum Rilis Modul

| # | Skenario | Kriteria Lulus |
|---|---|---|
| 1 | Boot tanpa sensor/LCD (`required = false`) | Sistem tetap `RUNNING`, modul lain aktif, tidak panic |
| 2 | WiFi + MQTT terhubung | `NET_UP` < 15s, `MQTT_CONNECTED` < 20s, data muncul di broker |
| 3 | Putus koneksi router 2 menit, lalu sambung | Buffer menampung data offline, flush otomatis saat reconnect |
| 4 | Kirim command MQTT (`relay/cmd`, `cmd/reboot`) | Dieksekusi oleh task `raf_cmd`, state relay & LCD sinkron |
| 5 | Jalankan 1 jam terus-menerus | `Overrun == 0`, `MissPer == 0`, tidak ada WDT reset, `min_heap > 30 KB` |
