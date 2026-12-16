/*
 * raf_ringbuf.c
 *
 *  RAF Utils - Ring Buffer (Multi-Instance + Global Default) & CRC
 *  Created on: 7 Sept 2026
 *      Author: Rafdi
 */
#include "raf_ringbuf.h"

#include <string.h>

#include "freertos/ringbuf.h"
#include "esp_log.h"

static const char *TAG = "RAF_RB";

static raf_rb_t s_default_rb = {0};

esp_err_t raf_rb_init(raf_rb_t *rb, size_t size)
{
    if (rb == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (rb->handle != NULL) {
        ESP_LOGW(TAG, "Already initialized, size unchanged");
        return ESP_OK;
    }

    size_t sz = (size == 0) ? RAF_RINGBUF_DEFAULT_SIZE : size;
    RingbufHandle_t h = xRingbufferCreate(sz, RINGBUF_TYPE_NOSPLIT);
    if (h == NULL) {
        ESP_LOGE(TAG, "Failed to allocate %u bytes", (unsigned)sz);
        return ESP_ERR_NO_MEM;
    }

    rb->handle = (void *)h;
    memset(&rb->stats, 0, sizeof(rb->stats));
    rb->stats.free_bytes = sz;
    return ESP_OK;
}

void raf_rb_deinit(raf_rb_t *rb)
{
    if (rb == NULL) {
        return;
    }
    if (rb->handle != NULL) {
        vRingbufferDelete((RingbufHandle_t)rb->handle);
        rb->handle = NULL;
    }
    memset(&rb->stats, 0, sizeof(rb->stats));
}

bool raf_rb_is_ready(const raf_rb_t *rb)
{
    return (rb != NULL) && (rb->handle != NULL);
}

bool raf_rb_send(raf_rb_t *rb, const void *data, size_t len, uint32_t wait_ms)
{
    if (rb == NULL || rb->handle == NULL || data == NULL || len == 0) {
        return false;
    }

    TickType_t ticks = (wait_ms == 0) ? 0 : pdMS_TO_TICKS(wait_ms);
    BaseType_t r = xRingbufferSend((RingbufHandle_t)rb->handle, data, len, ticks);
    if (r == pdTRUE) {
        __atomic_fetch_add(&rb->stats.total_sent, 1, __ATOMIC_RELAXED);
        return true;
    }
    __atomic_fetch_add(&rb->stats.dropped_packets, 1, __ATOMIC_RELAXED);
    return false;
}

bool raf_rb_send_from_isr(raf_rb_t *rb, const void *data, size_t len,
                          BaseType_t *px_high_prio_woken)
{
    if (rb == NULL || rb->handle == NULL || data == NULL || len == 0) {
        return false;
    }

    BaseType_t r = xRingbufferSendFromISR((RingbufHandle_t)rb->handle,
                                          data, len, px_high_prio_woken);
    if (r == pdTRUE) {
        __atomic_fetch_add(&rb->stats.total_sent, 1, __ATOMIC_RELAXED);
        return true;
    }
    __atomic_fetch_add(&rb->stats.dropped_packets, 1, __ATOMIC_RELAXED);
    return false;
}

void *raf_rb_receive(raf_rb_t *rb, size_t *item_size, uint32_t wait_ms)
{
    if (rb == NULL || rb->handle == NULL) {
        if (item_size != NULL) {
            *item_size = 0;
        }
        return NULL;
    }

    TickType_t ticks = (wait_ms == 0) ? 0 : pdMS_TO_TICKS(wait_ms);
    void *item = xRingbufferReceive((RingbufHandle_t)rb->handle,
                                    item_size, ticks);
    if (item != NULL) {
        __atomic_fetch_add(&rb->stats.total_received, 1, __ATOMIC_RELAXED);
    }
    return item;
}

void raf_rb_free(raf_rb_t *rb, void *item)
{
    if (rb != NULL && rb->handle != NULL && item != NULL) {
        vRingbufferReturnItem((RingbufHandle_t)rb->handle, item);
    }
}

raf_ringbuf_stats_t raf_rb_get_stats(const raf_rb_t *rb)
{
    raf_ringbuf_stats_t out;
    memset(&out, 0, sizeof(out));
    if (rb == NULL) {
        return out;
    }

    out.total_sent      = __atomic_load_n(&rb->stats.total_sent, __ATOMIC_RELAXED);
    out.total_received  = __atomic_load_n(&rb->stats.total_received, __ATOMIC_RELAXED);
    out.dropped_packets = __atomic_load_n(&rb->stats.dropped_packets, __ATOMIC_RELAXED);
    out.free_bytes      = (rb->handle != NULL)
                              ? xRingbufferGetCurFreeSize((RingbufHandle_t)rb->handle)
                              : 0;
    return out;
}

void raf_rb_reset_stats(raf_rb_t *rb)
{
    if (rb == NULL) {
        return;
    }
    rb->stats.total_sent      = 0;
    rb->stats.total_received  = 0;
    rb->stats.dropped_packets = 0;
    rb->stats.free_bytes      = (rb->handle != NULL)
                                    ? xRingbufferGetCurFreeSize((RingbufHandle_t)rb->handle)
                                    : 0;
}

esp_err_t raf_ringbuf_init(size_t size)
{
    esp_err_t err = raf_rb_init(&s_default_rb, size);
    if (err == ESP_OK) {
        size_t sz = (size == 0) ? RAF_RINGBUF_DEFAULT_SIZE : size;
        ESP_LOGI(TAG, "Ring buffer ready (%u bytes)", (unsigned)sz);
    }
    return err;
}

void raf_ringbuf_deinit(void)
{
    raf_rb_deinit(&s_default_rb);
    ESP_LOGI(TAG, "Deinitialized");
}

bool raf_ringbuf_is_ready(void)
{
    return raf_rb_is_ready(&s_default_rb);
}

bool raf_ringbuf_send(const void *data, size_t len, uint32_t wait_ms)
{
    return raf_rb_send(&s_default_rb, data, len, wait_ms);
}

bool raf_ringbuf_send_from_isr(const void *data, size_t len,
                                BaseType_t *px_high_prio_woken)
{
    return raf_rb_send_from_isr(&s_default_rb, data, len, px_high_prio_woken);
}

void *raf_ringbuf_receive(size_t *item_size, uint32_t wait_ms)
{
    return raf_rb_receive(&s_default_rb, item_size, wait_ms);
}

void raf_ringbuf_free(void *item)
{
    raf_rb_free(&s_default_rb, item);
}

raf_ringbuf_stats_t raf_ringbuf_get_stats(void)
{
    return raf_rb_get_stats(&s_default_rb);
}

void raf_ringbuf_reset_stats(void)
{
    raf_rb_reset_stats(&s_default_rb);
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
