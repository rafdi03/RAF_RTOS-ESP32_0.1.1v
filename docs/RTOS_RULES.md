# Aturan RTOS — Wajib Dipatuhi Semua Modul

Dokumen ini mengikat untuk `main/mod_*.c`, `components/raf_com`, dan modul apa pun
yang ditambahkan ke framework. Tujuannya satu: device tidak boleh macet, tidak boleh
kehabisan heap, dan kalau ada masalah harus kelihatan dari status/event, bukan dari
log yang berserakan.

| # | Aturan | Alasan |
|---|---|---|
| **R1** | Tidak ada blocking call di event handler (`wifi_event`, `mqtt_event`) | Handler berjalan di task ESP-IDF; blocking di sana = WiFi/MQTT macet total |
| **R2** | Setiap modul punya queue **bounded** (`xQueueCreate(depth, size)`) | Queue tanpa batas = OOM saat burst data |
| **R3** | Publish event: dari ISR pakai `xQueueSendFromISR`; dari task pakai timeout 0 | Tidak boleh block; event yang lambat lebih baik ketinggalan daripada memblokir pengirim |
| **R4** | Satu pemilik state koneksi: **netmgr**. Modul lain hanya baca `raf_com_netmgr_get_status()` | Menghindari race dan dua sumber kebenaran |
| **R5** | Prioritas: kontrol/sensor `RAF_PRIO_MID`, jaringan `RAF_PRIO_LOW`. Task event bus (dispatcher `raf_evt`) memakai `RAF_PRIO_REALTIME` agar pengukuran callback B1 akurat (netmgr/buffer memakai `RAF_PRIO_MID`). Jangan membuat task prioritas > 23 | Task WiFi ESP-IDF berprioritas 23; task di atasnya bisa membuat WiFi kelaparan |
| **R6** | Stack: ukur di hardware, sisakan **minimal 30% headroom** (`stack_high_water` dari `raf_task_get_stats`) | 2048 byte cukup untuk task sederhana, tidak untuk JSON/`snprintf` |
| **R7** | Task yang loop sendiri wajib feed WDT, atau lebih baik didaftarkan ke `raf_core` (otomatis feed) | Task di luar `raf_core` tidak dilindungi dan tidak di-feed |
| **R8** | Health task cek heap tiap 30 s; log warning bila `free_heap < APP_HEAP_MIN_WARN_BYTES` | Deteksi dini kebocoran memori |
| **R9** | ISR tidak boleh I2C/SPI, MQTT, `malloc`, atau `ESP_LOGI` | ISR harus pendek; semua kerja berat didelegasikan ke queue |
| **R10** | Jangan menahan mutex > 10 ms. Operasi panjang dipecah dua fase (salin data → lepas lock → proses) | Menahan lock lama memblokir task lain dan menaikkan jitter |
| **R11** | Validasi config saat init: pin invalid / kredensial kosong → log error + `ESP_ERR_INVALID_ARG` | Boot gagal harus ketahuan, bukan misterius |
| **R12** | `raf_com_init()` idempotent-safe: panggilan kedua → `ESP_ERR_INVALID_STATE` | Sopan untuk framework dan mencegah init ganda |

---

## Aturan Tambahan untuk `raf_core`

1. **Jangan** memanggil `esp_task_wdt_init/reconfigure` atau `esp_task_wdt_add` di modul
   lain — framework sudah memegang TWDT global.
2. Callback task **tidak boleh** menunggu event jaringan. Kalau butuh data jaringan,
   baca snapshot status (non-blocking) atau antre lewat queue.
3. `raf_com_publish()` (fase 3) dirancang **non-blocking**: saat offline, data masuk
   buffer dan fungsi langsung return `ESP_OK`.
4. Saat mengubah perioda runtime, gunakan `raf_task_set_period()`, jangan mengubah
   struct config sendiri.
5. `raf_stop()` tidak boleh dipanggil dari dalam callback task framework.

---

## Aturan Event Bus (`raf_com_event`, desain B1)

Satu queue, satu task dispatcher, subscriber dipanggil **berurutan**.
Konsekuensinya mengikat:

| # | Aturan | Alasan |
|---|---|---|
| **E1** | Callback subscriber **tidak boleh block** (`vTaskDelay`, `xQueueReceive` timeout > 0, I2C/SPI/UART/MQTT blocking) | Satu callback lambat menunda semua subscriber lain |
| **E2** | Target durasi callback **< 100 µs** (`RAF_COM_EVENT_SLOW_CB_US`). Framework mengukur; pelanggaran dihitung di `slow_callbacks` + di-log | Deteksi dini bottleneck bus |
| **E3** | Callback hanya boleh: set flag, `xEventGroupSetBits`, `xQueueSend` timeout 0 ke queue modul, atau increment counter | Menjaga E1/E2 |
| **E4** | Kerja berat (JSON, parsing, MQTT, LCD) dilakukan di task modul, bukan di callback | Delegasi kerja |
| **E5** | `raf_com_event_publish()` hanya valid saat bus RUNNING; queue penuh → event drop, **pengirim tidak pernah diblokir** | R1/R3 |
| **E6** | `raf_com_event_subscribe()` hanya sebelum `raf_com_start()` (tabel read-only saat running) | Tanpa lock di jalur dispatch |
| **E7** | Handler `esp_event` (WiFi/MQTT) hanya **publish** event, tidak memanggil logika | R1: handler berjalan di task IDF |

Pola benar:

```
esp_wifi WIFI_EVENT_STA_DISCONNECTED
  -> wifi_event_handler            [task IDF, hanya publish]
    -> raf_com_event_publish(WIFI_DOWN, reason)   [non-blocking]
      -> event task
        -> subscriber netmgr: xEventGroupSetBits() [< 100 us]
```

Pola salah (jangan):

```
esp_wifi WIFI_EVENT_STA_DISCONNECTED
  -> wifi_event_handler
    -> netmgr_process_disconnect()   [blocking -> WiFi macet total]
```

---

## Aturan File Sumber

Bukan aturan RTOS, tapi sudah terbukti menggagalkan build:

| # | Aturan | Kasus nyata |
|---|---|---|
| **S1** | Semua `.c/.h` **ASCII murni**. Jangan pakai `—`, `★`, `Ω`, `µ`, `→` | `idf.py` crash `UnicodeEncodeError: 'charmap'` di console cp1252 saat mencetak baris error compiler |
| **S2** | Jangan pernah menjalankan "convert to uppercase" pada file sumber | `#define` jadi `#DEFINE`, `0x27` jadi `0X27`, `2.5f` jadi `2.5F` — semuanya invalid |
| **S3** | Komentar boleh Indonesia, tapi tanpa karakter unicode | Sama dengan S1 |
| **S4** | Menambah file `.c` di `raf_com/src/` wajib menambah baris di `CMakeLists.txt` | `SRCS` eksplisit; kalau lupa → `undefined reference` |

---

## Aturan Hardware (dari Fase 0)

| Item | Wajib |
|---|---|
| Relay GPIO 4 | Pull-down 10 kΩ ke GND — relay harus OFF saat boot |
| Modul relay | Pakai optocoupler, bukan coil langsung dari GPIO |
| UART RX GPIO 5 | Pull-up 10 kΩ (strapping pin) |
| I2C SDA/SCL (16/17 dan 14/27) | Pull-up 4.7 kΩ ke 3V3 |
| LCD | Alamat default `0x27`; kalau kosong coba `0x3F` |
| IMU | MPU6050 default `0x68` |
| Board WROVER | PSRAM memakai GPIO 16/17 — LCD harus pindah pin (mis. 21/22) |

---

## Checklist Sebelum Klaim "Stabil"

- [ ] Boot < 3 detik, semua modul `required` register tanpa error
- [ ] Cabut router → event `WIFI_DOWN`, buffer terisi, reconnect < 30 detik
- [ ] Broker mati 5 menit → semua data ter-flush saat broker hidup
- [ ] 100 command berturut-turut → semua ter-dispatch, tidak crash
- [ ] Cabut listrik saat relay ON → boot dengan relay OFF
- [ ] Soak 24 jam → `free_heap` > 30 KB, tidak ada WDT trigger
- [ ] `stack_high_water` setiap task > 30% dari `stack_size`
- [ ] `raf_stop()` → `raf_init()` → `raf_start()` berhasil, tidak ada leak
