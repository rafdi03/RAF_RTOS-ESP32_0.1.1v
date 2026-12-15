# Jaminan & Kontrak Deterministik (GUARANTEES)

Dokumen ini mendefinisikan **apa yang dijamin** dan **apa yang tidak dijamin** oleh RAF Framework v1.0, beserta angka kontrak untuk metrik scheduler dan komunikasi.

---

## 1. Budget Eksekusi Task (`raf_core`)

FreeRTOS berjalan pada `CONFIG_FREERTOS_HZ = 100` (**1 tick = 10 ms**).

| Prioritas | Nilai | Penggunaan | Budget Durasi Callback |
|---|---|---|---|
| `RAF_PRIO_REALTIME` | 5 | Dispatcher internal (`raf_evt`) / time-critical | `< 100 us` (wajib singkat) |
| `RAF_PRIO_HIGH` | 4 | Kontrol aktuator (mis. `relay`), safety | `< 2 ms` |
| `RAF_PRIO_MID` | 3 | Sensor polling (`imu`, `uart`), `netmgr`, `raf_buf`, `raf_cmd` | `< 5 ms` (jika lebih, bug aplikasi) |
| `RAF_PRIO_LOW` | 2 | Display (`lcd`), `raf_health`, `monitor` | `< 20 ms` (selalu `< deadline_ms`) |
| `RAF_PRIO_BACKGROUND` | 1 | Tugas non-kritis / background | `< 50 ms` |

### Kapan Harus Curiga pada Metrik `raf_print_stats()`

- **`Overrun > 0`**: durasi callback melebihi `deadline_ms`. Periksa apakah ada I/O blocking atau delay di dalam callback.
- **`MissPer > 0`**: task telat bangun >= 1 perioda penuh. Biasanya disebabkan oleh task berprioritas lebih tinggi yang menyita CPU atau `period_ms` terlalu mepet (10-20 ms) untuk beban kerja yang berat.
- **`Jitter` (`max_jitter_us`)**: pada `CONFIG_FREERTOS_HZ = 100`, jitter normal akibat granulasi tick dan preemption WiFi/lwIP adalah `<= 10000 us` (10 ms). Jika > `period_ms / 2`, evaluasi prioritas atau core affinity.
- **`stack_high_water`**: sisa stack minimum **wajib >= 30%** dari `stack_size` yang dialokasikan.

---

## 2. Budget Latency Event Bus (`raf_com_event`)

Desain **B1** (1 queue, 1 task `raf_evt` prio 5, subscriber dipanggil berurutan):

- **Latency publish -> dispatch**: `< 100 us` (diukur di hardware setelah cold boot), selama queue (`RAF_COM_EVENT_QUEUE_DEPTH = 64`) belum penuh.
- **Budget callback subscriber**: `< 100 us` (`RAF_COM_EVENT_SLOW_CB_US`). Pelanggaran dicatat di `stats.slow_callbacks` dan di-log.
- **Pengecualian cold-boot**: 1 peringatan `subscriber lambat (~119 us)` dapat muncul sekali saat window DHCP akibat preemption task sistem/lwIP. Ini bukan pelanggaran B1.

---

## 3. Budget Boot Time

| Skenario | Target ke State `RUNNING` |
|---|---|
| Tanpa WiFi (`APP_ENABLE_WIFI 0`) | `< 2 detik` |
| WiFi normal (STA 2.4 GHz) | `< 10 detik` (`NET_UP` ~5-6 s, `MQTT_CONNECTED` ~9-10 s) |

---

## 4. Worst-Case Guarantees (Batas Terburuk)

| Subsistem | Jaminan Worst-Case |
|---|---|
| `raf_com_publish()` | **Tidak pernah blocking.** Jika MQTT offline, masuk offline buffer. Jika buffer penuh, item tertua dibuang (FIFO) dan `RAF_EV_BUFFER_FULL` dikirim. |
| `raf_com_event_publish()` | **Tidak pernah blocking** (timeout 0). Jika queue penuh (64 item), event dibuang dan `queue_dropped` bertambah. |
| `raf_com_cmd` | **Tidak pernah memblokir task MQTT.** Jika `cmd_queue_depth` (default 8) penuh, perintah baru dibuang dan `dropped_full` bertambah. |
| `raf_com_netmgr` | **Reconnect tanpa henti.** Exponential backoff `retry_delay_ms` x2 hingga maksimum `60000 ms` (60 s). Tidak pernah reboot-loop karena salah password atau router mati. |
| Watchdog (`TWDT`) | Timeout minimum `12000 ms`, otomatis diperpanjang menjadi `max_period + 3000 ms`. Task yang macet > timeout memicu panic + reboot (`RAF_CONFIG_WDT_TRIGGER_PANIC = 1`). |

---

## 5. Apa yang TIDAK Dijamin oleh Framework

1. **Persistence lintas reboot**: offline buffer berada di RAM, bukan flash/NVS. Data di buffer hilang jika device reboot atau kehilangan daya.
2. **Delivery guarantee untuk QoS 0 / command saat sibuk**: perintah MQTT yang datang saat `cmd_queue` penuh akan dibuang.
3. **Hard real-time sub-millisecond**: dengan tick FreeRTOS 10 ms dan stack WiFi/lwIP aktif, framework ini adalah *soft real-time* untuk aplikasi IoT/industri, bukan pengganti interrupt/DMA sub-ms.
4. **Isolasi crash antar task**: jika sebuah modul melakukan *null pointer dereference* atau *stack overflow*, seluruh ESP32 akan panic/reboot.
