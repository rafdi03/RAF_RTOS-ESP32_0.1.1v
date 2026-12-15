/*
 * raf_com_event.h
 *
 *  RAF Com - Event Bus (Fase 2a)
 *
 *  Desain: B1 - SATU queue, SATU consumer task, subscriber dipanggil
 *  berurutan. Ini disengaja: sederhana, deterministik, cukup untuk v1.0.
 *
 *  ATURAN SUBSCRIBER (WAJIB - B1):
 *   1. Callback TIDAK BOLEH block:
 *        - tidak ada vTaskDelay / vTaskDelayUntil
 *        - tidak ada xQueueReceive/xSemaphoreTake dengan timeout > 0
 *        - tidak ada I2C/SPI/UART blocking, tidak ada MQTT publish langsung
 *   2. Callback TIDAK BOLEH menulis NVS / filesystem.
 *   3. Target durasi: < RAF_COM_EVENT_SLOW_CB_US (100 us). Framework
 *      mengukur setiap callback; pelanggaran dihitung di
 *      stats.slow_callbacks dan di-log (rate-limited).
 *   4. Tugas callback HANYA: set flag, xEventGroupSetBits, xQueueSend
 *      timeout 0 ke queue modul sendiri, atau update counter.
 *   5. Kerja berat (JSON, parsing, MQTT, LCD) dikirim ke queue modul
 *      lalu diproses di task modul itu - bukan di callback.
 *
 *  ALUR YANG BENAR (contoh WiFi, Fase 2b):
 *    esp_wifi event handler (task IDF)
 *      -> raf_com_event_publish(RAF_EV_WIFI_DOWN, reason)   [non-blocking]
 *        -> event task
 *          -> subscriber netmgr: xEventGroupSetBits(...)     [< 100 us]
 *
 *  Subscribe HANYA boleh sebelum raf_com_start(). Setelah event task
 *  berjalan, tabel subscriber dianggap read-only (tanpa lock).
 */

#ifndef RAF_COM_EVENT_H_
#define RAF_COM_EVENT_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"

#include "raf_com_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================
 * Konfigurasi compile-time (override dengan -D)
 * ============================================================ */
#ifndef RAF_COM_EVENT_QUEUE_DEPTH
#define RAF_COM_EVENT_QUEUE_DEPTH 64
#endif

/** Jumlah event terakhir yang disimpan untuk diagnosa (/diag/events). */
#ifndef RAF_COM_EVENT_RECENT_MAX
#define RAF_COM_EVENT_RECENT_MAX 256
#endif

#ifndef RAF_COM_EVENT_MAX_SUBSCRIBERS
#define RAF_COM_EVENT_MAX_SUBSCRIBERS 16
#endif

/** Batas durasi callback subscriber (us). Lihat aturan B1. */
#ifndef RAF_COM_EVENT_SLOW_CB_US
#define RAF_COM_EVENT_SLOW_CB_US 100
#endif

#ifndef RAF_COM_EVENT_TASK_STACK
#define RAF_COM_EVENT_TASK_STACK 4096
#endif

/* ============================================================
 * Tipe
 * ============================================================ */
typedef struct {
    raf_com_event_t type;
    uint32_t        value;     /* payload numerik: reason/retry/error code */
    uint64_t        ts_us;     /* esp_timer_get_time() saat publish          */
    uint32_t        seq;       /* nomor urut; gap = ada event yang drop      */
} raf_com_event_msg_t;

typedef void (*raf_com_event_cb_t)(const raf_com_event_msg_t *ev, void *ctx);

typedef struct {
    uint32_t published;        /* total publish yang diterima bus      */
    uint32_t dispatched;       /* total event yang selesai didispatch  */
    uint32_t queue_dropped;    /* publish gagal karena queue penuh     */
    uint32_t slow_callbacks;   /* callback melebihi SLOW_CB_US         */
    uint32_t queue_high_water; /* queue terisi maksimum                */
    uint32_t subscribers;      /* slot subscriber terpakai             */
    uint32_t queue_depth;      /* kapasitas queue                      */
} raf_com_event_stats_t;

/* ============================================================
 * Lifecycle event bus (dipanggil oleh raf_com.c)
 * ============================================================ */

/** Buat queue + reset tabel subscriber. Tanpa task. Dipanggil raf_com_init(). */
esp_err_t raf_com_event_init(void);

/** Buat task dispatcher. Dipanggil raf_com_start(). */
esp_err_t raf_com_event_start(void);

/** Hentikan task dispatcher. Dipanggil raf_com_stop(). */
esp_err_t raf_com_event_stop(void);

/** Hapus queue. Hanya boleh dopo event_stop(). */
esp_err_t raf_com_event_deinit(void);

/* ============================================================
 * API aplikasi
 * ============================================================ */

/**
 * @brief Daftarkan subscriber. HANYA sebelum raf_com_start().
 *
 * STABILITY: EXTENDED (v1.x).
 *
 * Satu slot per pemanggilan; event yang sama boleh punya beberapa
 * subscriber (dipanggil berurutan sesuai urutan pendaftaran).
 *
 * @retval ESP_OK              terdaftar
 * @retval ESP_ERR_INVALID_ARG cb NULL / type tidak valid
 * @retval ESP_ERR_INVALID_STATE bus belum init, atau sudah RUNNING
 * @retval ESP_ERR_NO_MEM      tabel subscriber penuh
 */
esp_err_t raf_com_event_subscribe(raf_com_event_t type,
                                  raf_com_event_cb_t cb,
                                  void *ctx);

/**
 * @brief Publish event (task context). NON-BLOCKING.
 *
 * Queue penuh -> event dibuang, return ESP_ERR_NO_MEM; pengirim TIDAK
 * pernah diblokir (R3). Event tetap dicatat di ring buffer diagnosa.
 *
 * @retval ESP_ERR_INVALID_STATE bus belum RUNNING (kontrak state)
 */
esp_err_t raf_com_event_publish(raf_com_event_t type, uint32_t value);

/**
 * @brief Publish event dari ISR. NON-BLOCKING.
 *
 * @param pxWoken boleh NULL; diisi pdTRUE bila perlu yield setelah ISR.
 */
esp_err_t raf_com_event_publish_isr(raf_com_event_t type,
                                    uint32_t value,
                                    BaseType_t *pxWoken);

/** Salin hingga @p max event terakhir (urut lama -> baru). Return jumlah. */
size_t raf_com_event_recent(raf_com_event_msg_t *out, size_t max);

/** Log 16 event terakhir (untuk diagnosa cepat / fondasi /diag/events). */
void raf_com_event_dump_recent(void);

/** Snapshot statistik. Return false bila bus belum init. */
bool raf_com_event_get_stats(raf_com_event_stats_t *out);

/** True bila task dispatcher sedang berjalan. */
bool raf_com_event_is_running(void);

/** Nama event untuk log ("WIFI_DOWN", dst). */
const char *raf_com_event_name(raf_com_event_t type);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_EVENT_H_ */
