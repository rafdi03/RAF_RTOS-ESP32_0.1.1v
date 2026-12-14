/*
 * raf_com_buffer.h
 *
 *  RAF Com - Offline Buffer (Fase 3b)
 *
 *  Tujuan: data yang gagal dikirim saat offline tidak hilang. Buffer
 *  dibatasi (bounded) supaya RAM tidak tumbuh tanpa kendali:
 *    - kapasitas dihitung dari cfg->buffer.buffer_bytes pada init
 *    - queue penuh  -> item TERTUA dibuang (FIFO), event BUFFER_FULL
 *    - item terlalu panjang -> ditolak, event BUFFER_FULL
 *    - item lebih tua dari cfg->buffer.ttl_ms -> dibuang saat flush
 *
 *  Buffer TIDAK tahu apa itu MQTT. Ia memanggil "sink" yang didaftarkan
 *  modul transport (Fase 3a: raf_com_mqtt.c). Dengan begitu 3b bisa
 *  dibangun dan diuji sebelum 3a ada, dan tidak ada dependensi melingkar.
 *
 *  Sink dipanggil dari task buffer ("raf_buf"), bukan dari task pemanggil
 *  raf_com_buffer_push(). Sink boleh melakukan operasi jaringan singkat,
 *  tetapi TIDAK boleh memblokir lama (target < 50 ms); kalau gagal,
 *  buffer mencoba lagi 500 ms kemudian.
 *
 *  Nilai event RAF_EV_BUFFER_FULL:
 *    1 = overflow (item tertua dibuang)
 *    2 = payload terlalu panjang (ditolak)
 *    3 = TTL kedaluwarsa (dibuang saat flush)
 */

#ifndef RAF_COM_BUFFER_H_
#define RAF_COM_BUFFER_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include "raf_com_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RAF_COM_BUF_TOPIC_MAX 64
#define RAF_COM_BUF_DATA_MAX  192

/**
 * @brief Fungsi transport yang dipanggil saat flush.
 *
 * @return ESP_OK item terkirim dan boleh dihapus dari queue.
 *         Error apa pun -> item dipertahankan, dicoba lagi nanti.
 */
typedef esp_err_t (*raf_com_buffer_sink_t)(const char *topic,
                                           const char *data,
                                           int len,
                                           int qos,
                                           void *ctx);

typedef struct {
    uint32_t pushed;            /* total push diterima             */
    uint32_t sent;              /* total item berhasil dikirim     */
    uint32_t dropped_overflow;  /* item dibuang karena queue penuh */
    uint32_t dropped_ttl;       /* item dibuang karena kedaluwarsa */
    uint32_t rejected;          /* topic/data terlalu panjang      */
    uint32_t count;             /* isi queue saat snapshot         */
    uint32_t capacity;          /* kapasitas entri                 */
} raf_com_buffer_stats_t;

/** @brief Buat queue. Tanpa task. Dipanggil raf_com_init(). */
esp_err_t raf_com_buffer_init(const raf_com_cfg_t *cfg);

/** @brief Buat task flush. Dipanggil raf_com_start(). */
esp_err_t raf_com_buffer_start(void);

/** @brief Hentikan task flush (maks 1 detik). */
esp_err_t raf_com_buffer_stop(void);

/** @brief Hapus queue + semaphore. Aman walau belum init. */
esp_err_t raf_com_buffer_deinit(void);

/** @brief Daftarkan transport. Boleh dipanggil sebelum/sesudah start. */
esp_err_t raf_com_buffer_set_sink(raf_com_buffer_sink_t sink, void *ctx);

/**
 * @brief Masukkan item ke buffer. NON-BLOCKING.
 *
 * @retval ESP_ERR_INVALID_STATE buffer belum init
 * @retval ESP_ERR_INVALID_ARG   topic/data NULL
 * @retval ESP_ERR_INVALID_SIZE  topic/data melebihi batas
 * @retval ESP_ERR_NO_MEM        queue penuh dan item baru ikut gagal masuk
 */
esp_err_t raf_com_buffer_push(const char *topic, const char *data, int qos);

/** @brief Bangunkan task flush sekarang (mis. setelah MQTT connect). */
void raf_com_buffer_kick_flush(void);

size_t raf_com_buffer_count(void);
size_t raf_com_buffer_capacity(void);

/** @brief Snapshot statistik (aman dari task mana pun). */
raf_com_buffer_stats_t raf_com_buffer_get_stats(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_BUFFER_H_ */
