/*
 * raf_ringbuf.h
 *
 *  RAF Utils - Ring Buffer & CRC
 *  Created on: 7 Sept 2026
 *      Author: Rafdi
 *
 *  Single global instance, type RINGBUF_TYPE_NOSPLIT.
 *
 *  OWNERSHIP RULES:
 *   - raf_ringbuf_init() / raf_ringbuf_deinit() are NOT thread-safe.
 *     Call from a single place (ideally module init before raf_start()).
 *   - raf_ringbuf_send / send_from_isr / receive are safe from multiple tasks
 *     (guaranteed by the FreeRTOS ring buffer implementation).
 *   - Items returned by raf_ringbuf_receive() MUST be returned with
 *     raf_ringbuf_free(). Forgetting to free will quickly fill the buffer.
 */

#ifndef RAF_UTILS_RAF_RINGBUF_H_
#define RAF_UTILS_RAF_RINGBUF_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================
 * Configuration
 * ============================================================ */
#define RAF_RINGBUF_DEFAULT_SIZE   2048
#define RAF_PACKET_PREAMBLE        0xAA
#define RAF_PACKET_PAYLOAD_MAX     64

/* ============================================================
 * Types
 * ============================================================ */

/* Generic packet - for CRC-protected binary protocols */
typedef struct {
    uint8_t  preamble;
    uint8_t  msg_type;
    uint8_t  payload_len;
    uint8_t  payload[RAF_PACKET_PAYLOAD_MAX];
    uint16_t crc16;
} __attribute__((packed)) raf_packet_t;

typedef struct {
    uint32_t total_sent;
    uint32_t total_received;
    uint32_t dropped_packets;
    size_t   free_bytes;
} raf_ringbuf_stats_t;

typedef struct {
    void               *handle;
    raf_ringbuf_stats_t stats;
} raf_rb_t;

/* ============================================================
 * Handle-based Multi-Instance API
 * ============================================================ */

esp_err_t           raf_rb_init(raf_rb_t *rb, size_t size);
void                raf_rb_deinit(raf_rb_t *rb);
bool                raf_rb_is_ready(const raf_rb_t *rb);
bool                raf_rb_send(raf_rb_t *rb, const void *data, size_t len,
                                uint32_t wait_ms);
bool                raf_rb_send_from_isr(raf_rb_t *rb, const void *data,
                                         size_t len,
                                         BaseType_t *px_high_prio_woken);
void               *raf_rb_receive(raf_rb_t *rb, size_t *item_size,
                                   uint32_t wait_ms);
void                raf_rb_free(raf_rb_t *rb, void *item);
raf_ringbuf_stats_t raf_rb_get_stats(const raf_rb_t *rb);
void                raf_rb_reset_stats(raf_rb_t *rb);

/* ============================================================
 * Global Default Instance API (backward compatible)
 * ============================================================ */

/**
 * @brief Create the global ring buffer.
 *
 * @param size  Size in bytes; 0 = RAF_RINGBUF_DEFAULT_SIZE.
 *
 * Idempotent: if already created, size is NOT changed and statistics
 * are preserved (returns ESP_OK).
 */
esp_err_t raf_ringbuf_init(size_t size);

/** @brief Delete the ring buffer and reset statistics to zero. */
void      raf_ringbuf_deinit(void);

/** @brief true if the ring buffer has been created. */
bool      raf_ringbuf_is_ready(void);

bool      raf_ringbuf_send(const void *data, size_t len, uint32_t wait_ms);
bool      raf_ringbuf_send_from_isr(const void *data, size_t len,
                                     BaseType_t *px_high_prio_woken);

/**
 * @brief Receive one item.
 *
 * @param item_size  Receives the item size (may be NULL).
 * @param wait_ms    Wait time in ms; 0 = do not wait.
 * @return Pointer to item, or NULL. Must call raf_ringbuf_free() if non-NULL.
 */
void     *raf_ringbuf_receive(size_t *item_size, uint32_t wait_ms);

/** @brief Return item to the ring buffer (required after receive). */
void      raf_ringbuf_free(void *item);

raf_ringbuf_stats_t raf_ringbuf_get_stats(void);

/** @brief Reset statistics counters (not the buffer contents). */
void      raf_ringbuf_reset_stats(void);

void      raf_ringbuf_print_stats(void);

/* ============================================================
 * CRC Utilities
 * ============================================================ */

uint16_t raf_crc16(const void *data, size_t len);
bool     raf_verify_crc16(const void *data, size_t len, uint16_t expected);
uint32_t raf_crc32(const void *data, size_t len);
bool     raf_verify_crc32(const void *data, size_t len, uint32_t expected);

#ifdef __cplusplus
}
#endif

#endif /* RAF_UTILS_RAF_RINGBUF_H_ */
