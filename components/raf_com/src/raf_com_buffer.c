/*
 * raf_com_buffer.c
 *
 *  RAF Com - Offline Buffer (Fase 3b)
 *
 *  Satu queue FreeRTOS berisi entri ukuran tetap. Ukuran entri tetap
 *  dipilih supaya tidak ada alokasi dinamis per pesan (tidak ada
 *  fragmentasi heap) dan perilaku saat penuh bisa diprediksi.
 *
 *  Semua penghitung dilindungi spinlock singkat (portMUX). Tidak ada
 *  pemanggilan log/event di dalam critical section.
 */

#include "raf_com_buffer.h"

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "raf_com_event.h"

static const char *TAG = "RAF_BUF";

#define BUF_TASK_STACK   3072
#define BUF_TASK_PRIO    3          /* RAF_PRIO_MID */
#define BUF_POLL_MS      500
#define BUF_MAX_ENTRIES  64

typedef struct {
    char     topic[RAF_COM_BUF_TOPIC_MAX];
    char     data[RAF_COM_BUF_DATA_MAX];
    int      qos;
    uint32_t ts_ms;
} buf_entry_t;

static QueueHandle_t    s_queue    = NULL;
static SemaphoreHandle_t s_kick    = NULL;
static TaskHandle_t     s_task     = NULL;
static volatile bool    s_running  = false;

static size_t   s_capacity = 0;
static uint32_t s_ttl_ms   = 0;

static raf_com_buffer_sink_t s_sink     = NULL;
static void                 *s_sink_ctx = NULL;

static portMUX_TYPE           s_mux = portMUX_INITIALIZER_UNLOCKED;
static raf_com_buffer_stats_t s_stats;

static inline uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void stats_inc(uint32_t *field)
{
    portENTER_CRITICAL(&s_mux);
    (*field)++;
    portEXIT_CRITICAL(&s_mux);
}

/* ============================================================
 * Flush
 * ============================================================ */
static void buffer_drain(void)
{
    const raf_com_buffer_sink_t sink = s_sink;
    void *const ctx                  = s_sink_ctx;

    if (sink == NULL) {
        return;
    }

    for (;;) {
        if (!s_running) {
            return;
        }

        buf_entry_t e;
        if (xQueuePeek(s_queue, &e, 0) != pdTRUE) {
            return;
        }

        if (s_ttl_ms > 0 && (now_ms() - e.ts_ms) > s_ttl_ms) {
            (void)xQueueReceive(s_queue, &e, 0);
            stats_inc(&s_stats.dropped_ttl);
            (void)raf_com_event_publish(RAF_EV_BUFFER_FULL, 3);
            continue;
        }

        const esp_err_t err = sink(e.topic, e.data, (int)strlen(e.data),
                                   e.qos, ctx);
        if (err != ESP_OK) {
            /* Transport belum siap / offline: pertahankan item. */
            return;
        }

        if (xQueueReceive(s_queue, &e, 0) != pdTRUE) {
            return;
        }
        stats_inc(&s_stats.sent);
    }
}

static void buffer_task(void *arg)
{
    (void)arg;

    ESP_LOGI(TAG, "task flush jalan (prio=%d, stack=%d)",
             BUF_TASK_PRIO, BUF_TASK_STACK);

    while (s_running) {
        (void)xSemaphoreTake(s_kick, pdMS_TO_TICKS(BUF_POLL_MS));

        if (!s_running) {
            break;
        }
        buffer_drain();
    }

    ESP_LOGI(TAG, "task flush berhenti");
    s_task = NULL;
    vTaskDelete(NULL);
}

/* ============================================================
 * Lifecycle
 * ============================================================ */
esp_err_t raf_com_buffer_init(const raf_com_cfg_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_queue != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    size_t cap = cfg->buffer.buffer_bytes / sizeof(buf_entry_t);
    if (cap == 0) {
        ESP_LOGE(TAG, "buffer_bytes %u terlalu kecil (entri %u byte)",
                 (unsigned)cfg->buffer.buffer_bytes,
                 (unsigned)sizeof(buf_entry_t));
        return ESP_ERR_INVALID_ARG;
    }
    if (cap > BUF_MAX_ENTRIES) {
        cap = BUF_MAX_ENTRIES;
    }

    s_queue = xQueueCreate(cap, sizeof(buf_entry_t));
    if (s_queue == NULL) {
        ESP_LOGE(TAG, "gagal membuat queue");
        return ESP_ERR_NO_MEM;
    }

    s_kick = xSemaphoreCreateBinary();
    if (s_kick == NULL) {
        vQueueDelete(s_queue);
        s_queue = NULL;
        ESP_LOGE(TAG, "gagal membuat semaphore");
        return ESP_ERR_NO_MEM;
    }

    s_capacity = cap;
    s_ttl_ms   = cfg->buffer.ttl_ms;
    s_sink     = NULL;
    s_sink_ctx = NULL;

    portENTER_CRITICAL(&s_mux);
    memset(&s_stats, 0, sizeof(s_stats));
    portEXIT_CRITICAL(&s_mux);

    ESP_LOGI(TAG, "init: %u entri x %u byte (config %u byte), ttl %lu ms",
             (unsigned)s_capacity, (unsigned)sizeof(buf_entry_t),
             (unsigned)cfg->buffer.buffer_bytes, (unsigned long)s_ttl_ms);
    return ESP_OK;
}

esp_err_t raf_com_buffer_start(void)
{
    if (s_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_task != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    s_running = true;

    if (xTaskCreate(buffer_task, "raf_buf", BUF_TASK_STACK, NULL,
                    BUF_TASK_PRIO, &s_task) != pdPASS) {
        s_running = false;
        s_task    = NULL;
        ESP_LOGE(TAG, "gagal membuat task");
        return ESP_ERR_NO_MEM;
    }

    return ESP_OK;
}

esp_err_t raf_com_buffer_stop(void)
{
    if (s_task == NULL) {
        return ESP_OK;
    }

    s_running = false;
    if (s_kick != NULL) {
        (void)xSemaphoreGive(s_kick);
    }

    for (int i = 0; i < 20 && s_task != NULL; i++) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    if (s_task != NULL) {
        ESP_LOGW(TAG, "task tidak berhenti dalam 1 s - dihapus paksa");
        vTaskDelete(s_task);
        s_task = NULL;
    }

    ESP_LOGI(TAG, "stop");
    return ESP_OK;
}

esp_err_t raf_com_buffer_deinit(void)
{
    (void)raf_com_buffer_stop();

    if (s_kick != NULL) {
        vSemaphoreDelete(s_kick);
        s_kick = NULL;
    }
    if (s_queue != NULL) {
        vQueueDelete(s_queue);
        s_queue = NULL;
    }

    s_sink      = NULL;
    s_sink_ctx  = NULL;
    s_capacity  = 0;
    s_ttl_ms    = 0;
    s_running   = false;

    return ESP_OK;
}

/* ============================================================
 * API aplikasi
 * ============================================================ */
esp_err_t raf_com_buffer_set_sink(raf_com_buffer_sink_t sink, void *ctx)
{
    s_sink     = sink;
    s_sink_ctx = ctx;

    if (sink != NULL) {
        raf_com_buffer_kick_flush();
    }
    return ESP_OK;
}

esp_err_t raf_com_buffer_push(const char *topic, const char *data, int qos)
{
    if (s_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (topic == NULL || data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    const size_t topic_len = strlen(topic);
    const size_t data_len  = strlen(data);

    if (topic_len >= RAF_COM_BUF_TOPIC_MAX ||
        data_len >= RAF_COM_BUF_DATA_MAX) {
        stats_inc(&s_stats.rejected);
        ESP_LOGW(TAG, "tolak: topic %u B, data %u B (maks %d/%d)",
                 (unsigned)topic_len, (unsigned)data_len,
                 RAF_COM_BUF_TOPIC_MAX - 1, RAF_COM_BUF_DATA_MAX - 1);
        (void)raf_com_event_publish(RAF_EV_BUFFER_FULL, 2);
        return ESP_ERR_INVALID_SIZE;
    }

    buf_entry_t e;
    memset(&e, 0, sizeof(e));
    memcpy(e.topic, topic, topic_len);
    memcpy(e.data, data, data_len);
    e.qos   = qos;
    e.ts_ms = now_ms();

    bool overflow = false;

    if (xQueueSend(s_queue, &e, 0) != pdTRUE) {
        /* Penuh: buang yang tertua, lalu coba lagi. */
        buf_entry_t old;
        (void)xQueueReceive(s_queue, &old, 0);
        overflow = true;

        if (xQueueSend(s_queue, &e, 0) != pdTRUE) {
            stats_inc(&s_stats.dropped_overflow);
            (void)raf_com_event_publish(RAF_EV_BUFFER_FULL, 1);
            return ESP_ERR_NO_MEM;
        }
    }

    stats_inc(&s_stats.pushed);

    if (overflow) {
        stats_inc(&s_stats.dropped_overflow);
        ESP_LOGW(TAG, "queue penuh - item tertua dibuang");
        (void)raf_com_event_publish(RAF_EV_BUFFER_FULL, 1);
    }

    return ESP_OK;
}

void raf_com_buffer_kick_flush(void)
{
    if (s_kick != NULL) {
        (void)xSemaphoreGive(s_kick);
    }
}

size_t raf_com_buffer_count(void)
{
    return (s_queue != NULL)
               ? (size_t)uxQueueMessagesWaiting(s_queue)
               : 0;
}

size_t raf_com_buffer_capacity(void)
{
    return s_capacity;
}

raf_com_buffer_stats_t raf_com_buffer_get_stats(void)
{
    raf_com_buffer_stats_t out;

    portENTER_CRITICAL(&s_mux);
    out = s_stats;
    portEXIT_CRITICAL(&s_mux);

    out.count    = (uint32_t)raf_com_buffer_count();
    out.capacity = (uint32_t)s_capacity;

    return out;
}
