/*
 * raf_com_cmd.h
 *
 *  RAF Com - Command Dispatcher (Fase 3c)
 *
 *  Masalah yang diselesaikan:
 *    Callback MQTT berjalan di task MQTT milik IDF. Kalau di dalamnya
 *    kita mem-parse JSON atau menggerakkan relay, seluruh stack MQTT
 *    tertahan. Karena itu MQTT hanya menyalin pesan ke queue di sini
 *    (xQueueSend timeout 0), dan handler aplikasi dipanggil dari task
 *    "raf_cmd" yang terpisah.
 *
 *  Kontrak:
 *    - raf_com_cmd_register() hanya boleh sebelum raf_com_cmd_start()
 *      (yaitu sebelum raf_com_start()), supaya tabel handler tidak
 *      berubah saat task berjalan.
 *    - Topik untuk subscribe diserahkan lewat "subscribe function" yang
 *      didaftarkan modul MQTT (Fase 3a). cmd tidak meng-include MQTT.
 *    - Saat event RAF_EV_MQTT_CONNECTED diterima, task cmd melakukan
 *      subscribe ulang untuk semua topik yang terdaftar. Ini penting:
 *      subscribe harus diulang setiap reconnect.
 *
 *  Queue penuh -> perintah DIBUANG (bukan diblokir); ini disengaja untuk
 *  v1.0. Perintah yang datang saat device sibuk lebih baik hilang dan
 *  dicatat daripada menahan task MQTT.
 */

#ifndef RAF_COM_CMD_H_
#define RAF_COM_CMD_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include "raf_com_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RAF_COM_CMD_TOPIC_MAX    64
#define RAF_COM_CMD_DATA_MAX     256
#define RAF_COM_CMD_MAX_HANDLERS 8

typedef void (*raf_com_cmd_cb_t)(const char *topic,
                                 const char *data,
                                 size_t len,
                                 void *arg);

/** @brief Fungsi subscribe milik transport (diisi Fase 3a). */
typedef esp_err_t (*raf_com_cmd_subscribe_fn_t)(const char *topic,
                                                int qos,
                                                void *ctx);

typedef struct {
    uint32_t received;      /* pesan masuk queue                  */
    uint32_t dispatched;    /* handler dipanggil                  */
    uint32_t no_handler;    /* topik tanpa handler terdaftar      */
    uint32_t dropped_full;  /* queue penuh, pesan dibuang         */
    uint32_t rejected;      /* topik/data terlalu panjang         */
    uint32_t handlers;      /* jumlah handler terdaftar           */
} raf_com_cmd_stats_t;

/** @brief Siapkan tabel + subscribe event bus. Tanpa queue/task. */
esp_err_t raf_com_cmd_init(const raf_com_cfg_t *cfg);

/** @brief Buat queue + task dispatcher. Dipanggil raf_com_start(). */
esp_err_t raf_com_cmd_start(void);

/** @brief Hentikan task dispatcher (maks 1 detik). */
esp_err_t raf_com_cmd_stop(void);

/** @brief Hapus queue. Aman walau belum init/start. */
esp_err_t raf_com_cmd_deinit(void);

/**
 * @brief Daftarkan handler untuk satu topik (exact match).
 *
 * STABILITY: STABLE (v1.x).
 *
 * @retval ESP_ERR_INVALID_STATE sudah start / belum init
 * @retval ESP_ERR_NO_MEM      tabel handler penuh
 */
esp_err_t raf_com_cmd_register(const char *topic,
                               raf_com_cmd_cb_t cb,
                               void *arg);

/** @brief Daftarkan fungsi subscribe transport. Dipanggil 3a sebelum start. */
esp_err_t raf_com_cmd_set_subscribe_fn(raf_com_cmd_subscribe_fn_t fn,
                                       void *ctx);

/**
 * @brief Salin pesan MQTT ke queue. NON-BLOCKING. Dipanggil dari handler MQTT.
 *
 * @retval ESP_ERR_INVALID_STATE queue belum dibuat
 * @retval ESP_ERR_INVALID_ARG   pointer NULL / panjang <= 0
 * @retval ESP_ERR_INVALID_SIZE  melebihi RAF_COM_CMD_TOPIC_MAX/DATA_MAX
 * @retval ESP_ERR_NO_MEM        queue penuh
 */
esp_err_t raf_com_cmd_queue_push(const char *topic, int topic_len,
                                 const char *data, int data_len);

/** @brief Snapshot statistik (aman dari task mana pun). */
raf_com_cmd_stats_t raf_com_cmd_get_stats(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_CMD_H_ */
