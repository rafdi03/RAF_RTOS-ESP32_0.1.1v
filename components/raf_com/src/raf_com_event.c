/*
 * raf_com_event.c
 *
 *  RAF Com - Event Bus (Fase 2a), desain B1:
 *  satu queue + satu task dispatcher, subscriber berurutan.
 *
 *  Yang dijaga di sini:
 *   - R1/R3 : publish tidak pernah memblokir pengirim
 *   - R10   : critical section hanya untuk salin 20-24 byte / counter
 *   - B1    : durasi callback diukur, pelanggaran dihitung + di-log
 *
 *  Yang TIDAK dilakukan di sini:
 *   - memanggil subscriber dari konteks ISR (selalu lewat task)
 *   - memegang lock saat memanggil callback (cegah deadlock)
 */

#include "raf_com_event.h"

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "raf_scheduler.h"   /* RAF_PRIO_REALTIME (di atas netmgr/buffer/cmd, B1 akurat) */

static const char *TAG = "RAF_EVT";

/* Dipakai sebagai sentinel stop; tidak pernah sampai ke subscriber. */
#define RAF_EVT_STOP_SENTINEL ((raf_com_event_t)RAF_EV_MAX)

typedef struct {
    bool                used;
    raf_com_event_t     type;
    raf_com_event_cb_t  cb;
    void               *ctx;
} event_sub_t;

static QueueHandle_t      s_queue = NULL;
static TaskHandle_t       s_task  = NULL;
static volatile bool      s_running = false;

/* Melindungi ring buffer diagnosa + counter statistik. */
static portMUX_TYPE       s_mux = portMUX_INITIALIZER_UNLOCKED;

static raf_com_event_msg_t s_recent[RAF_COM_EVENT_RECENT_MAX];
static size_t              s_recent_head  = 0;   /* index tulis berikutnya */
static size_t              s_recent_count = 0;
static uint32_t            s_seq          = 0;

static raf_com_event_stats_t s_stats;
static event_sub_t           s_subs[RAF_COM_EVENT_MAX_SUBSCRIBERS];

/* ============================================================
 * Helper - WAJIB dipanggil saat critical section dipegang
 * ============================================================ */
static void recent_store_locked(const raf_com_event_msg_t *msg)
{
    s_recent[s_recent_head] = *msg;
    s_recent_head = (s_recent_head + 1) % RAF_COM_EVENT_RECENT_MAX;

    if (s_recent_count < RAF_COM_EVENT_RECENT_MAX) {
        s_recent_count++;
    }
    s_stats.published++;
}

static void high_water_locked(void)
{
    const UBaseType_t used = uxQueueMessagesWaiting(s_queue);
    if ((uint32_t)used > s_stats.queue_high_water) {
        s_stats.queue_high_water = (uint32_t)used;
    }
}

/* ============================================================
 * Task dispatcher
 * ============================================================ */
static void event_task(void *arg)
{
    (void)arg;

    raf_com_event_msg_t msg;

    for (;;) {
        if (xQueueReceive(s_queue, &msg, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        if (msg.type == RAF_EVT_STOP_SENTINEL) {
            break;
        }

        /* Ukur per callback, bukan seluruh loop: event tanpa subscriber
         * tidak boleh dilaporkan "lambat" hanya karena overhead scheduler
         * (terlihat di QEMU: 196 us untuk event tanpa subscriber). */
        uint32_t ran      = 0;
        uint32_t worst_us = 0;
        int      worst_i  = -1;

        for (size_t i = 0; i < RAF_COM_EVENT_MAX_SUBSCRIBERS; i++) {
            if (!s_subs[i].used || s_subs[i].type != msg.type) {
                continue;
            }

            const int64_t t0 = esp_timer_get_time();
            s_subs[i].cb(&msg, s_subs[i].ctx);
            const uint32_t dur_us =
                (uint32_t)(esp_timer_get_time() - t0);

            ran++;
            if (dur_us > worst_us) {
                worst_us = dur_us;
                worst_i  = (int)i;
            }
        }

        uint32_t slow_n = 0;
        portENTER_CRITICAL(&s_mux);
        s_stats.dispatched++;
        if (ran > 0 && worst_us > RAF_COM_EVENT_SLOW_CB_US) {
            s_stats.slow_callbacks++;
            slow_n = s_stats.slow_callbacks;
        }
        portEXIT_CRITICAL(&s_mux);

        /* Rate-limited: 5 pertama, lalu tiap 100. Jangan banjiri UART. */
        if (slow_n != 0 && (slow_n <= 5 || (slow_n % 100) == 0)) {
            ESP_LOGW(TAG,
                     "subscriber lambat: %lu us (batas %d us), event=%s, "
                     "slot=%d, total=%lu - callback WAJIB < batas (B1)",
                     (unsigned long)worst_us,
                     (int)RAF_COM_EVENT_SLOW_CB_US,
                     raf_com_event_name(msg.type),
                     worst_i,
                     (unsigned long)slow_n);
        }
    }

    portENTER_CRITICAL(&s_mux);
    s_task    = NULL;
    s_running = false;
    portEXIT_CRITICAL(&s_mux);

    ESP_LOGI(TAG, "task dispatcher berhenti");
    vTaskDelete(NULL);
}

/* ============================================================
 * Lifecycle
 * ============================================================ */
esp_err_t raf_com_event_init(void)
{
    if (s_queue != NULL) {
        ESP_LOGE(TAG, "init: sudah diinisialisasi");
        return ESP_ERR_INVALID_STATE;
    }

    s_queue = xQueueCreate(RAF_COM_EVENT_QUEUE_DEPTH,
                           sizeof(raf_com_event_msg_t));
    if (s_queue == NULL) {
        ESP_LOGE(TAG, "init: gagal membuat queue (%d x %u byte)",
                 (int)RAF_COM_EVENT_QUEUE_DEPTH,
                 (unsigned)sizeof(raf_com_event_msg_t));
        return ESP_ERR_NO_MEM;
    }

    memset(s_recent, 0, sizeof(s_recent));
    memset(s_subs, 0, sizeof(s_subs));
    memset(&s_stats, 0, sizeof(s_stats));

    s_recent_head  = 0;
    s_recent_count = 0;
    s_seq          = 0;
    s_stats.queue_depth = RAF_COM_EVENT_QUEUE_DEPTH;

    ESP_LOGI(TAG, "init: queue=%d, recent=%d, max_subscriber=%d",
             (int)RAF_COM_EVENT_QUEUE_DEPTH,
             (int)RAF_COM_EVENT_RECENT_MAX,
             (int)RAF_COM_EVENT_MAX_SUBSCRIBERS);

    return ESP_OK;
}

esp_err_t raf_com_event_start(void)
{
    if (s_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_running || s_task != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    s_running = true;

    if (xTaskCreate(event_task, "raf_evt", RAF_COM_EVENT_TASK_STACK, NULL,
                    RAF_PRIO_REALTIME, &s_task) != pdPASS) {
        s_running = false;
        s_task    = NULL;
        ESP_LOGE(TAG, "start: gagal membuat task (stack %d)",
                 (int)RAF_COM_EVENT_TASK_STACK);
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "start: dispatcher aktif (prio=%d, stack=%d)",
             (int)RAF_PRIO_REALTIME, (int)RAF_COM_EVENT_TASK_STACK);
    return ESP_OK;
}

esp_err_t raf_com_event_stop(void)
{
    if (s_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    TaskHandle_t task;
    portENTER_CRITICAL(&s_mux);
    task = s_task;
    portEXIT_CRITICAL(&s_mux);

    if (task == NULL) {
        s_running = false;
        return ESP_OK;
    }

    /* Tolak publish baru, lalu bangunkan task dengan sentinel. */
    s_running = false;

    raf_com_event_msg_t stop = { .type = RAF_EVT_STOP_SENTINEL };
    if (xQueueSend(s_queue, &stop, pdMS_TO_TICKS(50)) != pdTRUE) {
        ESP_LOGW(TAG, "stop: sentinel gagal dikirim (queue penuh)");
    }

    for (int i = 0; i < 100; i++) {          /* maks 1 detik */
        portENTER_CRITICAL(&s_mux);
        const bool gone = (s_task == NULL);
        portEXIT_CRITICAL(&s_mux);

        if (gone) {
            ESP_LOGI(TAG, "stop: dispatcher berhenti");
            return ESP_OK;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    ESP_LOGE(TAG, "stop: task tidak berhenti dalam 1 s - dipaksa");
    vTaskDelete(task);

    portENTER_CRITICAL(&s_mux);
    s_task = NULL;
    portEXIT_CRITICAL(&s_mux);

    return ESP_OK;
}

esp_err_t raf_com_event_deinit(void)
{
    TaskHandle_t task;
    portENTER_CRITICAL(&s_mux);
    task = s_task;
    portEXIT_CRITICAL(&s_mux);

    if (task != NULL) {
        ESP_LOGE(TAG, "deinit: task masih berjalan, panggil stop dulu");
        return ESP_ERR_INVALID_STATE;
    }
    if (s_queue != NULL) {
        vQueueDelete(s_queue);
        s_queue = NULL;
    }

    memset(s_subs, 0, sizeof(s_subs));
    memset(&s_stats, 0, sizeof(s_stats));
    s_recent_head  = 0;
    s_recent_count = 0;

    return ESP_OK;
}

/* ============================================================
 * Publish
 * ============================================================ */
esp_err_t raf_com_event_publish(raf_com_event_t type, uint32_t value)
{
    if (s_queue == NULL || !s_running) {
        return ESP_ERR_INVALID_STATE;
    }

    raf_com_event_msg_t msg = {
        .type  = type,
        .value = value,
        .ts_us = (uint64_t)esp_timer_get_time(),
    };

    portENTER_CRITICAL(&s_mux);
    msg.seq = ++s_seq;
    recent_store_locked(&msg);
    portEXIT_CRITICAL(&s_mux);

    if (xQueueSend(s_queue, &msg, 0) != pdTRUE) {
        portENTER_CRITICAL(&s_mux);
        s_stats.queue_dropped++;
        portEXIT_CRITICAL(&s_mux);
        return ESP_ERR_NO_MEM;
    }

    portENTER_CRITICAL(&s_mux);
    high_water_locked();
    portEXIT_CRITICAL(&s_mux);

    return ESP_OK;
}

esp_err_t raf_com_event_publish_isr(raf_com_event_t type,
                                    uint32_t value,
                                    BaseType_t *pxWoken)
{
    if (s_queue == NULL || !s_running) {
        return ESP_ERR_INVALID_STATE;
    }

    raf_com_event_msg_t msg = {
        .type  = type,
        .value = value,
        .ts_us = (uint64_t)esp_timer_get_time(),
    };

    portENTER_CRITICAL_ISR(&s_mux);
    msg.seq = ++s_seq;
    recent_store_locked(&msg);
    portEXIT_CRITICAL_ISR(&s_mux);

    BaseType_t woken = pdFALSE;
    if (xQueueSendFromISR(s_queue, &msg, &woken) != pdTRUE) {
        portENTER_CRITICAL_ISR(&s_mux);
        s_stats.queue_dropped++;
        portEXIT_CRITICAL_ISR(&s_mux);
    } else {
        portENTER_CRITICAL_ISR(&s_mux);
        high_water_locked();
        portEXIT_CRITICAL_ISR(&s_mux);
    }

    if (pxWoken != NULL) {
        *pxWoken = woken;
    }

    return ESP_OK;
}

/* ============================================================
 * Subscribe
 * ============================================================ */
esp_err_t raf_com_event_subscribe(raf_com_event_t type,
                                  raf_com_event_cb_t cb,
                                  void *ctx)
{
    if (s_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (cb == NULL || type < 0 || type >= RAF_EV_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_running) {
        ESP_LOGE(TAG, "subscribe setelah start - tidak diizinkan");
        return ESP_ERR_INVALID_STATE;
    }

    for (size_t i = 0; i < RAF_COM_EVENT_MAX_SUBSCRIBERS; i++) {
        if (s_subs[i].used) {
            continue;
        }
        s_subs[i].used = true;
        s_subs[i].type = type;
        s_subs[i].cb   = cb;
        s_subs[i].ctx  = ctx;

        portENTER_CRITICAL(&s_mux);
        s_stats.subscribers++;
        portEXIT_CRITICAL(&s_mux);

        ESP_LOGI(TAG, "subscribe: %s (slot %u)",
                 raf_com_event_name(type), (unsigned)i);
        return ESP_OK;
    }

    ESP_LOGE(TAG, "subscribe: tabel penuh (%d slot)",
             (int)RAF_COM_EVENT_MAX_SUBSCRIBERS);
    return ESP_ERR_NO_MEM;
}

/* ============================================================
 * Diagnosa
 * ============================================================ */
size_t raf_com_event_recent(raf_com_event_msg_t *out, size_t max)
{
    if (out == NULL || max == 0 || s_queue == NULL) {
        return 0;
    }

    size_t n;

    portENTER_CRITICAL(&s_mux);
    n = (s_recent_count < max) ? s_recent_count : max;
    for (size_t i = 0; i < n; i++) {
        const size_t idx =
            (s_recent_head + RAF_COM_EVENT_RECENT_MAX - n + i) %
            RAF_COM_EVENT_RECENT_MAX;
        out[i] = s_recent[idx];
    }
    portEXIT_CRITICAL(&s_mux);

    return n;
}

void raf_com_event_dump_recent(void)
{
    raf_com_event_msg_t buf[16];
    const size_t n = raf_com_event_recent(buf, 16);

    ESP_LOGI(TAG, "--- %u event terakhir ---", (unsigned)n);

    for (size_t i = 0; i < n; i++) {
        ESP_LOGI(TAG, "  #%lu %s value=%lu ts=%llu us",
                 (unsigned long)buf[i].seq,
                 raf_com_event_name(buf[i].type),
                 (unsigned long)buf[i].value,
                 (unsigned long long)buf[i].ts_us);
    }
}

bool raf_com_event_get_stats(raf_com_event_stats_t *out)
{
    if (out == NULL || s_queue == NULL) {
        return false;
    }

    portENTER_CRITICAL(&s_mux);
    *out = s_stats;
    portEXIT_CRITICAL(&s_mux);

    return true;
}

bool raf_com_event_is_running(void)
{
    return s_running;
}

const char *raf_com_event_name(raf_com_event_t type)
{
    switch (type) {
    case RAF_EV_WIFI_STARTED:       return "WIFI_STARTED";
    case RAF_EV_WIFI_UP:            return "WIFI_UP";
    case RAF_EV_WIFI_DOWN:          return "WIFI_DOWN";
    case RAF_EV_NET_UP:             return "NET_UP";
    case RAF_EV_NET_DOWN:           return "NET_DOWN";
    case RAF_EV_MQTT_CONNECTED:     return "MQTT_CONNECTED";
    case RAF_EV_MQTT_DISCONNECTED:  return "MQTT_DISCONNECTED";
    case RAF_EV_MQTT_PUBLISH_FAILED:return "MQTT_PUBLISH_FAILED";
    case RAF_EV_BUFFER_FULL:        return "BUFFER_FULL";
    case RAF_EV_CMD_RECEIVED:       return "CMD_RECEIVED";
    case RAF_EV_HEALTH_WARN:        return "HEALTH_WARN";
    case RAF_EV_MAX:                return "STOP";
    default:                        return "UNKNOWN";
    }
}
