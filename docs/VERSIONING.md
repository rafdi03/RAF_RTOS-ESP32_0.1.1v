# Versioning, Kompatibilitas & Siklus Konfigurasi

Dokumen ini menetapkan aturan rilis, jaminan kompatibilitas API, serta desain siklus konfigurasi untuk pengembangan jangka panjang.

---

## 1. Kebijakan Semver (Semantic Versioning)

RAF Framework mengikuti format `MAJOR.MINOR.PATCH`:

- **v1.x Stability Guarantee**: API publik (`STABLE`) di v1.0 dijaga kompatibel minimal **2 tahun**.
- **PATCH (`1.0.x`)**: perbaikan bug internal dan dokumentasi. **Tidak ada** perubahan signature API atau struct publik.
- **MINOR (`1.1.0`, `1.2.0`)**: penambahan fungsi/modul baru dan penambahan field di akhir struct `EXTENDED`. Tidak menghapus API yang ada.
- **MAJOR (`2.0.0`)**: boleh mengubah atau menghapus API lama setelah masa deprecate.

### Aturan Deprecation & Struct Compatibility
1. Fungsi yang akan dihapus wajib ditandai `__attribute__((deprecated("pesan pengganti")))` minimal **1 rilis MINOR** sebelum dihapus di rilis MAJOR berikutnya.
2. Pada struct `EXTENDED` (mis. `raf_com_status_t`, `raf_com_health_t`, `raf_com_cfg_t`), field baru hanya boleh **ditambahkan di akhir struct**. Jangan mengakses field berdasarkan offset/index mentah.
3. **Release tag bersifat permanen (immutable)**: tag seperti `v1.0-core` atau `v1.0-fase3-hw-verified` tidak boleh digeser/di-force-update. Perbaikan baru selalu mendapat commit dan tag baru.

---

## 2. Tingkat Stabilitas API (Trust Boundaries)

Setiap deklarasi di header publik diberi komentar `STABILITY`:

| Tingkat | Janji | Contoh |
|---|---|---|
| **STABLE** | Stabil lintas v1.x. Perubahan breaking hanya di v2.0. | `raf_init()`, `raf_start()`, `raf_task_register()`, `raf_app_register_modules()`, `raf_com_publish()`, `raf_com_cmd_register()` |
| **EXTENDED** | Boleh ditambah field/opsi di v1.x minor dengan panduan migrasi. | `raf_com_status_t`, `raf_com_health_t`, `raf_task_stats_t` |
| **INTERNAL** | Detail implementasi; boleh berubah kapan saja tanpa pemberitahuan. | Helper internal, `raf_com_netmgr_status_t` detail, state internal |

---

## 3. Desain Config Lifecycle (Target v1.1)

Pada v1.0, seluruh konfigurasi bersifat *compile-time* di `main/app_config.h` lalu diteruskan ke `raf_com_init()` saat boot. Untuk kebutuhan lapangan di v1.1 (ubah threshold/perioda tanpa reflash), arsitektur yang disiapkan adalah 3 lapis:

```
1. Compile-time default (main/app_config.h)
          |
          v  (ditimpa jika ada di NVS dan valid)
2. NVS persisted value (namespace "raf_cfg")
          |
          v  (ditimpa saat runtime via MQTT / Console / HTTP)
3. Runtime override (volatile di RAM, atau simpan ke NVS)
```

### Konvensi & Aturan Migrasi ke v1.1
- **Konvensi Key NVS**: `raf_cfg_<modul>_<param>` (maks 15 karakter untuk key NVS ESP-IDF, mis. `hlth_per_ms`, `imu_alert_g`, `buf_ttl_ms`).
- **API Abstraksi yang Direncanakan**:
  - `esp_err_t raf_config_get_int(const char *key, int32_t def_val, int32_t *out);`
  - `esp_err_t raf_config_set_int(const char *key, int32_t val, bool persist);`
  - `esp_err_t raf_config_reset(void);`
- **Validasi Wajib**: jika nilai di NVS berada di luar range aman atau korup, fungsi getter **wajib fallback** ke nilai default compile-time dan mencatat warning, tidak pernah memakai nilai sampah.
- **Catatan untuk Modul Baru Mulai Sekarang**: hindari menyebar `#define` langsung ke logika dalam task; simpan parameter kerja di struct state modul agar nanti mudah dihubungkan ke `raf_config_get_*` atau perintah runtime.
