/*
 * raf_com_link.h
 *
 *  RAF Com - Modular Wired Link Router (UART <-> CAN Bus)
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 *
 *  Mendukung switching by-request:
 *    - "C01" -> aktifkan UART (jika tersedia; jika gagal tetap di transport aktif)
 *    - "C02" -> aktifkan CAN Bus (jika tidak terdeteksi tetap di UART)
 *  Menggunakan TX Ring Buffer (RINGBUF_TYPE_NOSPLIT) + dedicated TX task
 *  agar pengiriman data banyak tetap non-blocking dan tidak kehilangan data
 *  saat pembacaan RX berlangsung.
 */

#ifndef RAF_COM_LINK_H_
#define RAF_COM_LINK_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    RAF_LINK_UART = 0,
    RAF_LINK_CAN  = 1,
} raf_com_link_type_t;

typedef struct {
    raf_com_link_type_t active_link;
    uint32_t            tx_queued;
    uint32_t            tx_sent;
    uint32_t            tx_dropped;
    uint32_t            fallbacks;
} raf_com_link_stats_t;

typedef void (*raf_com_link_rx_cb_t)(const char *line,
                                     raf_com_link_type_t src,
                                     void *ctx);

esp_err_t raf_com_link_init(void);
esp_err_t raf_com_link_start(void);
esp_err_t raf_com_link_stop(void);
esp_err_t raf_com_link_deinit(void);

esp_err_t raf_com_link_set_rx_cb(raf_com_link_rx_cb_t cb, void *ctx);

/**
 * @brief Antrekan string ke TX Ring Buffer untuk dikirim lewat link aktif.
 *
 * Non-blocking; jika link aktif gagal saat TX, otomatis fallback ke link
 * cadangan yang sehat.
 */
esp_err_t raf_com_link_send(const char *str);

/**
 * @brief Pilih transport aktif secara manual (dengan cek kesehatan & fallback).
 */
esp_err_t raf_com_link_select(raf_com_link_type_t target);

raf_com_link_type_t  raf_com_link_get_active(void);
const char          *raf_com_link_name(raf_com_link_type_t link);
raf_com_link_stats_t raf_com_link_get_stats(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_LINK_H_ */
