# Rencana Restrukturisasi `raf_com`

Status: **Fase 1 selesai, Fase 2a (event bus), 2b (WiFi), 2c (netmgr),
Fase 3b (offline buffer), 3c (command dispatcher) selesai (13 Des 2026)** —
component baru sudah dibuild, config tunggal sudah ada,
`raf_com_init()` + `raf_com_start()` berfungsi, event bus non-blocking aktif
(queue 64, subscriber 16, recent 256), WiFi STA hanya mem-publish event,
netmgr memegang seluruh logika reconnect dengan backoff 2-60 detik.
Offline buffer (bounded, overflow buang tertua, TTL, sink terpisah) dan command
dispatcher (queue perintah, handler task terpisah, subscribe ulang saat
MQTT_CONNECTED) juga sudah ada. Kode lama dipindah ke `legacy/raf_com_legacy/`
(tidak dibuilt) dan hanya sebagai referensi. Berikutnya: Fase 3a (MQTT),
3d (health), Fase 4, Fase 5, Fase 6.

Catatan: jalur WiFi/netmgr belum diuji di hardware (QEMU tidak punya PHY WiFi).
Checklist H13-H18 ada di `docs/FASE1_KENDALA.md`.

Bagian di bawah adalah rencana lengkap yang masih berlaku untuk Fase 3-6.

---

## 1. Masalah yang Memblokir

| # | Masalah | Bukti |
|---|---|---|
| 1 | Nama file di CMakeLists tidak cocok dengan file asli | CMake minta `raf_com.c`, `raf_com_wifi.c`, `com_*`; yang ada `raf_com_hub.c`, `raf_wifi.c`, dst. |
| 2 | Header tidak ada | `raf_com.h` meng-include `raf_com_wifi.h`, `raf_com_gsm.h`, `raf_com_mqtt.h`, `raf_com_ota.h`, `raf_com_net_mgr.h` |
| 3 | Dependency header legacy | source meng-include `main.h`, `COM.h`, `com_wifi.h`, `com_net_manager.h`, `com_gsm.h`, `com_mqtt.h`, `com_ota.h` |
| 4 | API lama vs baru bercampur | header `raf_com_mqtt_init()` vs source `com_mqtt_init(uri, id)`; `raf_com_mqtt_subscribe()` tidak ada implementasi |
| 5 | Tipe tidak sinkron | `raf_net_manager.h` memakai `com_net_iface_t`, sedangkan `raf_com_types.h` punya `raf_net_iface_t` |
| 6 | Makro konfigurasi duplikat/salah ketik | `RAF_raf_com_gsm_APN`, `RAF_raf_com_RAF_COM_GSM_PIN_TX`, `WIFI_PASS_DEFAULT`, `GSM_PIN_RX` (tidak terdefinisi) |
| 7 | Kode aplikasi bocor ke framework | `raf_mqtt.c` memanggil `relay_*`, `dht22_*`, `ds18b20_*`, `tds_*`, `jsn_*`, `do_*` |
| 8 | Tidak ada slot OTA | `CONFIG_PARTITION_TABLE_SINGLE_APP=y` -> `esp_ota_get_next_update_partition()` = NULL |

---

## 2. Arsitektur Target — 3 Lapis

```
APPLICATION (kode tim)
-------------------------------------------------------------
LAPIS 3: SERVICE   MQTT · HTTP server · OTA · Command dispatcher
                   Offline buffer · Remote log · NTP
-------------------------------------------------------------
LAPIS 2: NET       WiFi · Ethernet · GSM · Net manager (failover)
-------------------------------------------------------------
LAPIS 1: FIELDBUS  Modbus RTU/TCP · CAN · LoRa · BLE · ESP-NOW
-------------------------------------------------------------
CORE: Event bus · Config · Health · Time
```

Aturan yang tidak boleh dilanggar:

1. **Framework tidak tahu domain aplikasi.** Tidak ada `relay_*`, `dht22_*`,
   `jsn_*` di `raf_com`. Interaksi aplikasi lewat callback registration.
2. **Satu lapis = satu tanggung jawab.** WiFi tidak tahu MQTT. MQTT tidak tahu
   interface mana yang aktif. Keduanya bicara lewat net manager.
3. **Semua status dibaca lewat `_get_status()`**, bukan variabel global.
4. **Setiap modul punya `last_error` + timestamp**, bisa di-query runtime.

---

## 3. Struktur File Target

```
components/raf_com/
├── CMakeLists.txt
├── Kconfig.projbuild
├── include/
│   ├── raf_com.h                 # umbrella
│   ├── raf_com_types.h
│   ├── raf_com_config.h
│   ├── raf_com_event.h
│   ├── raf_com_health.h
│   ├── raf_com_time.h
│   ├── net/
│   │   ├── raf_com_net.h
│   │   ├── raf_com_wifi.h
│   │   ├── raf_com_eth.h
│   │   ├── raf_com_gsm.h
│   │   └── raf_com_netmgr.h
│   ├── service/
│   │   ├── raf_com_mqtt.h
│   │   ├── raf_com_http.h
│   │   ├── raf_com_ota.h
│   │   ├── raf_com_cmd.h
│   │   ├── raf_com_buffer.h
│   │   ├── raf_com_log.h
│   │   └── raf_com_proto.h
│   └── fieldbus/
│       ├── raf_com_modbus.h
│       ├── raf_com_can.h
│       ├── raf_com_lora.h
│       ├── raf_com_ble.h
│       └── raf_com_espnow.h
└── src/
    └── raf_com_<modul>.c
```

Konvensi nama: **`raf_com_<modul>.c`**. Tidak ada lagi `raf_wifi.c`.

---

## 4. API Inti

```c
/* Init */
esp_err_t raf_com_init(void);
esp_err_t raf_com_start(void);

/* Event bus */
esp_err_t raf_com_event_subscribe(raf_com_event_t ev,
                                  raf_com_event_cb_t cb, void *arg);
esp_err_t raf_com_event_publish(raf_com_event_t ev, void *data, size_t len);
esp_err_t raf_com_event_dump_recent(raf_com_event_t *out, size_t max);

/* Network */
esp_err_t raf_com_wifi_configure(const raf_com_wifi_cfg_t *cfg);
esp_err_t raf_com_gsm_configure(const raf_com_gsm_cfg_t *cfg);
esp_err_t raf_com_netmgr_set_priority(raf_com_iface_t pri,
                                      raf_com_iface_t fallback);
raf_com_netmgr_status_t raf_com_netmgr_get_status(void);

/* MQTT */
esp_err_t raf_com_mqtt_configure(const raf_com_mqtt_cfg_t *cfg);
esp_err_t raf_com_mqtt_publish(const char *topic, const void *data,
                               size_t len, int qos);
esp_err_t raf_com_mqtt_subscribe(const char *topic,
                                 raf_com_mqtt_cb_t cb, void *arg);
raf_com_mqtt_status_t raf_com_mqtt_get_status(void);

/* OTA */
esp_err_t raf_com_ota_start_url(const char *url);
raf_com_ota_status_t raf_com_ota_get_status(void);

/* HTTP diag: /status /stats /diag/events /log /health */
esp_err_t raf_com_http_start(uint16_t port);

/* Buffer offline */
esp_err_t raf_com_buffer_push(const char *topic, const void *payload,
                              size_t len, uint32_t ttl_ms);
esp_err_t raf_com_buffer_flush(void);
size_t    raf_com_buffer_count(void);

/* Command dispatcher */
esp_err_t raf_com_cmd_register(const char *cmd_name,
                               raf_com_cmd_handler_t handler, void *arg);

/* Health */
raf_com_health_t raf_com_health_get(void);
```

Yang **tidak boleh** ada di `raf_com`: `raf_com_relay_*`, `raf_com_dht22_*`,
`raf_com_sensor_*`, atau akses langsung ke handle `mqtt_client`.

---

## 5. Urutan Kerja (jangan paralel)

**Minggu 1 — Fondasi**
1. Rename file ke `raf_com_<modul>.c`, perbaiki CMakeLists. Verifikasi build.
2. Satukan config di `raf_com_config.h`, hapus makro duplikat.
3. Buat `raf_com_event.h/.c` (event bus).
4. Bersihkan `raf_com_types.h` dari sisa `com_*`.
5. Ganti partition table ke `factory + ota_0 + ota_1`, aktifkan rollback.

**Minggu 2 — Network**
6. Pecah `raf_wifi.c` -> `net/wifi` (STA + event saja).
7. Reconnect dipindah ke `netmgr`, bukan di WiFi.
8. Tambah `raf_com_netmgr_get_status()`.
9. GSM mengikuti pola WiFi; failover lewat event bus.

**Minggu 3 — Service**
10. `raf_mqtt.c` -> `service/mqtt` tanpa kode relay/sensor.
11. `raf_com_buffer.h/.c` — offline buffer (pakai `raf_ringbuf`).
12. `raf_com_cmd.h/.c` — dispatcher.
13. MQTT publish saat offline -> buffer, flush saat reconnect.

**Minggu 4 — Observability**
14. `raf_com_health` + beacon task.
15. `raf_com_http` — `/status`, `/diag/events`, `/log`, `/health`.
16. `raf_com_log` — remote log.
17. `raf_com_time` — NTP.

**Minggu 5 — OTA + Hardening**
18. `raf_com_ota` memakai `raf_com_http` + netmgr.
19. Progress OTA via MQTT `device/<id>/ota/status`.
20. Uji rollback firmware rusak.

**Minggu 6 — Dokumentasi + Contoh**
21. `examples/industrial_gateway/`.
22. README + test matrix.

Estimasi: 6-8 minggu sambil kerja lain, 3-4 minggu full-time.

---

## 6. Test Matrix Minimal

| Skenario | Kriteria lulus |
|---|---|
| WiFi putus -> GSM naik | MQTT reconnect < 30 s, data tidak hilang |
| GSM putus -> WiFi balik | failover balik, buffer flush |
| Broker mati 5 menit | buffer > 0, flush saat broker naik |
| Buffer overflow | evict tertua, event `BUFFER_FULL`, tidak crash |
| OTA firmware invalid | rollback, device tetap UP |
| Power loss saat OTA 50% | boot normal, tidak brick |
| 100 command simultan | semua ter-dispatch |
| Jalan 7 hari | `min_free_heap` > 30 KB |
| Publish 1/dt 30 hari | NVS tidak habis |

---

## 7. Langkah Pertama yang Disarankan

Sebelum menyentuh kode: buat tag/baseline `v1.0-core` (build saat ini sudah hijau),
lalu aktifkan `raf_com` **hanya setelah** CMakeLists + header + tipe konsisten.
Gunakan feature flag (`Kconfig.projbuild`) agar modul baru default OFF.
