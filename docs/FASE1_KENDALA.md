# Kendala Fase 1 — Yang Belum Diverifikasi

Dokumen ini mencatat **secara eksplisit** apa yang sudah terbukti dan apa yang
belum, supaya saat board datang tinggal eksekusi checklist — bukan mengingat-ingat.

Terakhir diperbarui: 2026-12-14 (setelah Fase 3d health, fix MQTT broker/cred, flash 4MB, event prio 5).

---

## 1. Sudah terbukti (tanpa hardware)

| Item | Bukti |
|---|---|
| Configure + build ESP-IDF v6.0, target `esp32` | `idf.py build` sukses, **0 warning, 0 error** |
| `raf_com.c` + `raf_com_event.c` ikut dikompilasi & dilink | tidak ada undefined reference |
| `raf_com_wifi.c` + `raf_com_netmgr.c` ikut dikompilasi & dilink | build sukses, 0 warning |
| `raf_com_buffer.c` + `raf_com_cmd.c` ikut dikompilasi & dilink | build sukses, 0 warning |
| `raf_com_mqtt.c` + `raf_com_mqtt.h` ikut dikompilasi & dilink | build sukses, 0 warning |
| `raf_com_health.c` + `raf_com_health.h` ikut dikompilasi & dilink | build sukses, 0 warning |
| Flash 4MB + partition single app large | `CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y`, `CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE=y`; build: app 0xcc6c0 B, partisi 0x177000 B (45% free) |
| Event bus dispatcher di prio 5 (di atas worker) | `raf_com_event.c` pakai `RAF_PRIO_REALTIME`; log: `dispatcher aktif (prio=5)` |
| MQTT kredensial EMQX (`emqx`/`public`) di config | `APP_MQTT_USER/PASS` diisi; `mosquitto_sub` tanpa kredensial ditolak broker (`All subscription requests were denied`), dengan kredensial konek OK |
| Sink buffer (mqtt) + subscribe fn cmd (mqtt) | sink = `raf_com_mqtt_publish_now`, subscribe fn = `raf_com_mqtt_subscribe` |
| Selftest buffer + command (`APP_ENABLE_COM_SELFTEST 1`) di QEMU | `HASIL: LULUS`: overflow membuang item tertua, payload terlalu panjang ditolak, flush memanggil sink 15/15, command handler terpanggil 1/1 |
| Ukuran binary & sisa partisi | `idf.py size` (lihat laporan Fase 2b/2c/3b/3c/3a) |
| Jalur selftest (`APP_ENABLE_*_SELFTEST 1`) ikut dikompilasi | build sukses, 0 warning |
| Config invalid tidak merusak state | kode: validasi gagal → state tetap `UNINITIALIZED` |
| Kontrak state (publish sebelum RUNNING → `INVALID_STATE`) | kode + selftest init |
| Boot QEMU dengan `APP_ENABLE_WIFI 0` | `RAF_COM: start OK - state RUNNING (event bus)`, 0 error, 0 reset |
| Bagi tugas WiFi vs netmgr | `esp_wifi_connect()` hanya ada di `raf_com_netmgr.c` (bisa di-grep) |

## 2. BELUM terbukti — butuh board

| # | Item | Cara uji |
|---|---|---|
| H1 | Boot nyata < 3 detik, tidak panic | `idf.py -p COMx flash monitor` |
| H2 | `raf_com_init()` + `raf_com_start()` sukses di boot | cek log `start OK — state RUNNING` |
| H3 | Event bus: 1000 event/detik tidak drop | set `APP_ENABLE_EVENT_SELFTEST 1`, cek `HASIL: LULUS` |
| H4 | Deteksi subscriber lambat | selftest yang sama, cek `slow_callbacks >= 1` + log warning |
| H5 | WDT tidak trigger saat idle | biarkan 10 menit, tidak ada reboot |
| H6 | Relay OFF saat boot (GPIO 4) | ukur pin / relay sebelum firmware aktif |
| H7 | LCD di alamat `0x27`/`0x3F` | scan I2C (Fase 4) |
| H8 | IMU di `0x68` | scan I2C (Fase 4) |
| H9 | UART GPIO 5 tidak mengganggu boot | boot 10x, tidak masuk mode download |
| H10 | `stack_high_water` tiap task > 30% | `raf_print_stats()` setelah 10 menit |
| H11 | `raf_com_stop()` lalu `raf_stop()` tidak deadlock | panggil manual dari konsol/test (Fase 5) |
| H12 | Heap tidak turun selama 24 jam | soak test (Fase 5) |
| H13 | WiFi dapat IP di jaringan nyata | log `RAF_WIFI: got IP 192.168.x.x` < 15 detik |
| H14 | Cabut router: `WIFI_DOWN` + backoff benar | log `NET_DOWN reason=...`, lalu `connect attempt #1..` dengan jeda 2/4/8/16/32/60 s |
| H15 | Pasang router: pulih otomatis | log `NET_UP`, `retry_count` kembali 0 |
| H16 | WiFi salah password: tidak reboot-loop | `WIFI_DOWN reason=15` (4WAY_HANDSHAKE_TIMEOUT), backoff sampai 60 s, device tetap hidup |
| H17 | Stack netmgr cukup | `uxTaskGetStackHighWaterMark` / `raf_print_stats()` setelah 10 menit |
| H18 | `esp_wifi_connect()` hanya dipanggil netmgr | review log: tidak ada dua sumber retry, tidak ada spam connect |
| H19 | Buffer overflow membuang item tertua (bukan block) | selftest 3b: `dropped_overflow >= 5`, queue tetap 15 entri |
| H20 | Payload buffer terlalu panjang ditolak | selftest 3b: push data > 191 B -> `ESP_ERR_INVALID_SIZE`, `rejected=1` |
| H21 | Buffer flush mengirim semua item | selftest 3b: `sent=15`, `count=0`, sink dipanggil 15 kali |
| H22 | Command masuk queue lalu handler dipanggil | selftest 3c: `hits=1`, `dispatched=1` |
| H23 | Subscribe MQTT command ulang pada reconnect | kode: `subscribe_all()` dipanggil saat `RAF_EV_MQTT_CONNECTED` |

## 3. Belum bisa diuji karena belum ada kode

| Item | Fase | Status |
|---|---|---|
| MQTT connect, LWT | 3 | kode sudah ada (`raf_com_mqtt.c`), runtime belum teruji (butuh hardware) |
| Command dispatcher (relay/reboot) | 3–4 | mekanisme ada + selftest LULUS di QEMU; perilaku relais belum diuji |
| HTTP `/status`, `/diag/events` | 6 | belum ada kode |
| OTA + rollback | butuh keputusan flash 2 MB vs 4 MB |

## 4. Keputusan yang masih menggantung / sudah diputuskan

| Keputusan | Status | Dampak |
|---|---|---|
| Flash **4 MB** + partition single app large | **Diputuskan (2026-12-14)** | OTA 2-slot masih butuh ganti partisi (Fase 6), tapi ukuran flash sudah aman |
| **WROOM vs WROVER** | Masih menggantung | WROVER: LCD 16/17 bentrok PSRAM; sudah ada `APP_BOARD_WROVER` di `app_config.h` |
| Pull-down GPIO 4 / pull-up GPIO 5 / pull-up I2C | Masih menggantung | reliabilitas & relay OFF saat boot, sebelum Fase 4 |
| Broker MQTT: TLS atau plain? | Dev: plain `mqtt://broker.emqx.io:1883` + kredensial `emqx/public` | Produksi wajib pindah ke broker private + TLS + ACL unik |
| `APP_DEVICE_ID` unik per device | **Diputuskan (dev):** `esp32-dev-01-a1b2` | Harus diganti suffix unik sebelum flash device lain ke broker publik |

## 5. Cara menjalankan selftest

```c
// main/app_config.h
#define APP_ENABLE_INIT_SELFTEST   1
#define APP_ENABLE_EVENT_SELFTEST  1
#define APP_ENABLE_COM_SELFTEST    1
```

Lalu:

```
idf.py build flash monitor
```

Hasil yang diharapkan di log:

```
[selftest] init(NULL)              -> ESP_ERR_INVALID_ARG
[selftest] init(cfg kosong)        -> ESP_ERR_INVALID_ARG
[selftest] init(ssid kosong)       -> ESP_ERR_INVALID_ARG
[selftest] init(keepalive 0)       -> ESP_ERR_INVALID_ARG
[selftest] publish sebelum start   -> ESP_ERR_INVALID_STATE
[selftest] state akhir = 0 (harap 0 = UNINITIALIZED)
...
subscriber lambat: 2xxx us (batas 100 us), event=HEALTH_WARN ...
[selftest] fast_cb=1000 (harap 1000) slow_cb=1 (harap 1)
[selftest] HASIL: LULUS
```

**Jangan lupa balikkan kedua flag ke `0` sebelum rilis** — selftest memakan
waktu boot (~1,5 detik) dan memicu warning yang disengaja.

## 6. Catatan QEMU

- QEMU (`qemu-xtensa` 9.2.2) sudah dipasang di mesin ini; `idf.py qemu` berfungsi.
- **WiFi tidak bisa dijalankan di QEMU.** Saat `esp_wifi_start()` dieksekusi,
  emulator berhenti dengan:

  ```
  assert failed: esp_phy_enable phy_init.c:333
  (phy_module_has_clock_bits(PHY_INIT_MODEM_CLOCK_REQUIRED_BITS))
  ```

  Itu batas emulasi PHY, bukan bug framework. Untuk uji boot di QEMU set
  `APP_ENABLE_WIFI 0` di `app_config.h`; jalur WiFi/netmgr dilewati dan boot
  bersih. **Kembalikan ke `1` sebelum flash ke board.**
- Pada boot **dengan selftest**, pernah muncul satu baris
  `task_wdt: esp_task_wdt_reset(707): task not found`. Penyebabnya: framework
  mengubah `idle_core_mask` TWDT menjadi 0 saat reconfigure, dan idle task
  sempat memanggil reset sebelum unsubscribe selesai. Muncul **sekali**, tidak
  berulang, dan **tidak muncul pada boot final (selftest 0)**. Bukan bug
  framework; kalau mengganggu, set `CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0=n`.
- Timing QEMU tidak representatif: callback kosong terukur 157-296 us pada
  event pertama (cold start). Ukur ulang di hardware sebelum menyimpulkan
  pelanggaran B1.

## 7. Gate sebelum Fase 4

Fase 4 (relay/IMU/LCD/UART) tidak boleh dimulai sebelum ketiga
berikut lulus di hardware:

- [x] Boot -> `RAF_WIFI: got IP` < 10 detik (log user 2026-12-14: ~5.6 s, RSSI -35)
- [x] Boot -> `RAF_NETMGR: NET_UP` < 15 detik (log user 2026-12-14)
- [x] Boot -> `RAF_MQTT: connected (n=1)` < 20 detik (log user 2026-12-14: ~9.1 s)
- [ ] Laptop subscribe `device/<id>/#` lihat `online 1` (butuh flash firmware dengan kredensial emqx/public; mosquitto butuh `-u emqx -P public`)
- [ ] Publish 1 Hz 10 menit dari device -> laptop terima semua tanpa drop
- [ ] Cabut router -> `MQTT_DISCONNECTED` -> buffer > 0 -> pasang -> flush sukses
- [ ] Command dari laptop ter-dispatch (handler dummy OK)
- [ ] 1 jam tanpa reboot/WDT

Catatan runtime 2026-12-14 (log user): tidak ada warning flash size mismatch;
satu `subscriber lambat: 119 us` muncul sekali saat cold-boot DHCP (preemption
lwIP, bukan callback blocking). Verifikasi `mosquitto_sub` ke `broker.emqx.io`
harus pakai kredensial `-u emqx -P public`; tanpa itu broker menolak request
subscribe.
