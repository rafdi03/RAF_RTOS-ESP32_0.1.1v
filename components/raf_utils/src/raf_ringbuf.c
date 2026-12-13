/*
 * raf_ringbuf.c
 *
 *  RAF Utils — Ring Buffer & CRC
 *  Created on: 7 Sept 2026
 *      Author: Rafdi
 */
#include "raf_ringbuf.h"
#include "freertos/ringbuf.h"
#include "esp_log.h"

static const char *TAG = "RAF_RB";

static RingbufHandle_t      s_ringbuf = NULL;
static raf_ringbuf_stats_t  s_stats   = {0};

esp_err_t raf_ringbuf_init(size_t size)
{
    if (s_ringbuf != NULL) {
        ESP_LOGW(TAG, "Already initialized, size unchanged");
        return ESP_OK;
    }

    size_t sz = (size == 0) ? RAF_RINGBUF_DEFAULT_SIZE : size;

    s_ringbuf = xRingbufferCreate(sz, RINGBUF_TYPE_NOSPLIT);
    if (s_ringbuf == NULL) {
        ESP_LOGE(TAG, "Failed to allocate %u bytes", (unsigned)sz);
        return ESP_ERR_NO_MEM;
    }

    s_stats.total_sent      = 0;
    s_stats.total_received  = 0;
    s_stats.dropped_packets = 0;
    s_stats.free_bytes      = sz;

    ESP_LOGI(TAG, "Ring buffer ready (%u bytes)", (unsigned)sz);
    return ESP_OK;
}

void raf_ringbuf_deinit(void)
{
    if (s_ringbuf != NULL) {
        vRingbufferDelete(s_ringbuf);
        s_ringbuf = NULL;
    }

    /* Reset statistik supaya instance berikutnya tidak mewarisi angka lama */
    s_stats.total_sent      = 0;
    s_stats.total_received  = 0;
    s_stats.dropped_packets = 0;
    s_stats.free_bytes      = 0;

    ESP_LOGI(TAG, "Deinitialized");
}

bool raf_ringbuf_is_ready(void)
{
    return (s_ringbuf != NULL);
}

bool raf_ringbuf_send(const void *data, size_t len, uint32_t wait_ms)
{
    if (s_ringbuf == NULL || data == NULL || len == 0) return false;

    TickType_t ticks = (wait_ms == 0) ? 0 : pdMS_TO_TICKS(wait_ms);
    BaseType_t r = xRingbufferSend(s_ringbuf, data, len, ticks);

    if (r == pdTRUE) {
        __atomic_fetch_add(&s_stats.total_sent, 1, __ATOMIC_RELAXED);
        return true;
    }
    __atomic_fetch_add(&s_stats.dropped_packets, 1, __ATOMIC_RELAXED);
    return false;
}

bool raf_ringbuf_send_from_isr(const void *data, size_t len,
                                BaseType_t *px_high_prio_woken)
{
    if (s_ringbuf == NULL || data == NULL || len == 0) return false;

    BaseType_t r = xRingbufferSendFromISR(s_ringbuf, data, len,
                                           px_high_prio_woken);
    if (r == pdTRUE) {
        __atomic_fetch_add(&s_stats.total_sent, 1, __ATOMIC_RELAXED);
        return true;
    }
    __atomic_fetch_add(&s_stats.dropped_packets, 1, __ATOMIC_RELAXED);
    return false;
}

void *raf_ringbuf_receive(size_t *item_size, uint32_t wait_ms)
{
    if (s_ringbuf == NULL) {
        if (item_size) *item_size = 0;
        return NULL;
    }

    TickType_t ticks = (wait_ms == 0) ? 0 : pdMS_TO_TICKS(wait_ms);
    void *item = xRingbufferReceive(s_ringbuf, item_size, ticks);

    if (item != NULL) {
        __atomic_fetch_add(&s_stats.total_received, 1, __ATOMIC_RELAXED);
    }
    return item;
}

void raf_ringbuf_free(void *item)
{
    if (s_ringbuf != NULL && item != NULL) {
        vRingbufferReturnItem(s_ringbuf, item);
    }
}

raf_ringbuf_stats_t raf_ringbuf_get_stats(void)
{
    if (s_ringbuf != NULL) {
        s_stats.free_bytes = xRingbufferGetCurFreeSize(s_ringbuf);
    }

    raf_ringbuf_stats_t out;
    out.total_sent      = __atomic_load_n(&s_stats.total_sent, __ATOMIC_RELAXED);
    out.total_received  = __atomic_load_n(&s_stats.total_received, __ATOMIC_RELAXED);
    out.dropped_packets = __atomic_load_n(&s_stats.dropped_packets, __ATOMIC_RELAXED);
    out.free_bytes      = s_stats.free_bytes;
    return out;
}

void raf_ringbuf_reset_stats(void)
{
    s_stats.total_sent      = 0;
    s_stats.total_received  = 0;
    s_stats.dropped_packets = 0;
    s_stats.free_bytes      = (s_ringbuf != NULL)
                              ? xRingbufferGetCurFreeSize(s_ringbuf)
                              : 0;
}

void raf_ringbuf_print_stats(void)
{
    raf_ringbuf_stats_t st = raf_ringbuf_get_stats();
    ESP_LOGI(TAG, "Sent:%lu Recv:%lu Drop:%lu Free:%u",
             (unsigned long)st.total_sent,
             (unsigned long)st.total_received,
             (unsigned long)st.dropped_packets,
             (unsigned)st.free_bytes);
}

/* ============================================================
 * CRC
 * ============================================================ */

uint16_t raf_crc16(const void *data, size_t len)
{
    if (data == NULL || len == 0) return 0;
    return esp_rom_crc16_le(UINT16_MAX, (const uint8_t *)data, len);
}

bool raf_verify_crc16(const void *data, size_t len, uint16_t expected)
{
    if (data == NULL || len == 0) return false;
    return (esp_rom_crc16_le(UINT16_MAX, (const uint8_t *)data, len) == expected);
}

uint32_t raf_crc32(const void *data, size_t len)
{
    if (data == NULL || len == 0) return 0;
    return esp_rom_crc32_le(UINT32_MAX, (const uint8_t *)data, len);
}

bool raf_verify_crc32(const void *data, size_t len, uint32_t expected)
{
    if (data == NULL || len == 0) return false;
    return (esp_rom_crc32_le(UINT32_MAX, (const uint8_t *)data, len) == expected);
}
