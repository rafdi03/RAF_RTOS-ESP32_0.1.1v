/*
 * raf_com_cmd.c
 *
 *  RAF Com - Command Dispatcher (Phase 3c)
 *
 *  Three rules upheld:
 *    1. The MQTT task only copies messages into the queue (non-blocking).
 *       No parsing or actions happen there (R1).
 *    2. Application handlers are called from the "raf_cmd" task, one by one.
 *    3. Resubscribing happens on every MQTT_CONNECTED event, because the
 *       broker discards subscriptions on reconnect.
 */

#include "raf_com_cmd.h"

#include <string.h>

#include "esp_log.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "raf_com_event.h"

static const char *TAG = "RAF_CMD";

#define CMD_TASK_STACK   4096
#define CMD_TASK_PRIO    4          /* RAF_PRIO_HIGH: commands must stay responsive */
#define CMD_POLL_MS      200
#define CMD_MAX_DEPTH    32

typedef struct {
    char   topic[RAF_COM_CMD_TOPIC_MAX];
    char   data[RAF_COM_CMD_DATA_MAX];
    size_t len;
} cmd_msg_t;

typedef struct {
    char             topic[RAF_COM_CMD_TOPIC_MAX];
    raf_com_cmd_cb_t cb;
    void            *arg;
} cmd_handler_t;

static QueueHandle_t s_queue   = NULL;
static TaskHandle_t  s_task    = NULL;
static bool          s_ready   = false;
static bool          s_started = false;
static volatile bool s_running = false;

static cmd_handler_t s_handlers[RAF_COM_CMD_MAX_HANDLERS];
static size_t        s_handler_count = 0;

static raf_com_cmd_subscribe_fn_t s_sub_fn  = NULL;
static void                      *s_sub_ctx = NULL;
static volatile bool              s_need_sub = false;

static portMUX_TYPE       s_mux = portMUX_INITIALIZER_UNLOCKED;
static raf_com_cmd_stats_t s_stats;

static void stats_inc(uint32_t *field)
{
    portENTER_CRITICAL(&s_mux);
    (*field)++;
    portEXIT_CRITICAL(&s_mux);
}

/* ============================================================
 * Event bus subscriber (B1: only sets flag)
 * ============================================================ */
static void on_mqtt_connected(const raf_com_event_msg_t *ev, void *ctx)
{
    (void)ev;
    (void)ctx;
    s_need_sub = true;
}

static void subscribe_all(void)
{
    if (s_sub_fn == NULL) {
        return;
    }

    for (size_t i = 0; i < s_handler_count; i++) {
        const esp_err_t err = s_sub_fn(s_handlers[i].topic, 1, s_sub_ctx);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "subscribe '%s' failed: %s",
                     s_handlers[i].topic, esp_err_to_name(err));
        } else {
            ESP_LOGI(TAG, "resubscribed '%s'", s_handlers[i].topic);
        }
    }
}

/* ============================================================
 * Dispatch
 * ============================================================ */
static void dispatch(const cmd_msg_t *m)
{
    for (size_t i = 0; i < s_handler_count; i++) {
        if (strcmp(s_handlers[i].topic, m->topic) == 0) {
            stats_inc(&s_stats.dispatched);
            (void)raf_com_event_publish(RAF_EV_CMD_RECEIVED, (uint32_t)i);
            s_handlers[i].cb(m->topic, m->data, m->len, s_handlers[i].arg);
            return;
        }
    }

    stats_inc(&s_stats.no_handler);
    ESP_LOGW(TAG, "no handler for '%s'", m->topic);
    (void)raf_com_event_publish(RAF_EV_CMD_RECEIVED, 0);
}

static void cmd_task(void *arg)
{
    (void)arg;

    ESP_LOGI(TAG, "dispatcher task running (prio=%d, stack=%d)",
             CMD_TASK_PRIO, CMD_TASK_STACK);

    while (s_running) {
        cmd_msg_t m;

        if (xQueueReceive(s_queue, &m, pdMS_TO_TICKS(CMD_POLL_MS)) == pdTRUE) {
            dispatch(&m);
        }

        if (s_need_sub) {
            s_need_sub = false;
            subscribe_all();
        }
    }

    ESP_LOGI(TAG, "dispatcher task stopped");
    s_task = NULL;
    vTaskDelete(NULL);
}

/* ============================================================
 * Lifecycle
 * ============================================================ */
esp_err_t raf_com_cmd_init(const raf_com_cfg_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_ready) {
        return ESP_ERR_INVALID_STATE;
    }

    s_handler_count = 0;
    memset(s_handlers, 0, sizeof(s_handlers));

    portENTER_CRITICAL(&s_mux);
    memset(&s_stats, 0, sizeof(s_stats));
    portEXIT_CRITICAL(&s_mux);

    s_need_sub = false;

    ESP_RETURN_ON_ERROR(
        raf_com_event_subscribe(RAF_EV_MQTT_CONNECTED, on_mqtt_connected,
                                NULL),
        TAG, "subscribe MQTT_CONNECTED");

    s_ready = true;

    ESP_LOGI(TAG, "init: max %d handlers, data %d B, queue depth %d",
             RAF_COM_CMD_MAX_HANDLERS, RAF_COM_CMD_DATA_MAX - 1,
             cfg->buffer.cmd_queue_depth);
    return ESP_OK;
}

esp_err_t raf_com_cmd_register(const char *topic,
                               raf_com_cmd_cb_t cb,
                               void *arg)
{
    if (topic == NULL || cb == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_ready || s_started) {
        return ESP_ERR_INVALID_STATE;
    }

    const size_t len = strlen(topic);
    if (len == 0 || len >= RAF_COM_CMD_TOPIC_MAX) {
        return ESP_ERR_INVALID_SIZE;
    }
    if (s_handler_count >= RAF_COM_CMD_MAX_HANDLERS) {
        ESP_LOGE(TAG, "handler table full (%d)",
                 RAF_COM_CMD_MAX_HANDLERS);
        return ESP_ERR_NO_MEM;
    }

    cmd_handler_t *h = &s_handlers[s_handler_count];
    memcpy(h->topic, topic, len);
    h->topic[len] = '\0';
    h->cb         = cb;
    h->arg        = arg;
    s_handler_count++;

    portENTER_CRITICAL(&s_mux);
    s_stats.handlers = (uint32_t)s_handler_count;
    portEXIT_CRITICAL(&s_mux);

    ESP_LOGI(TAG, "register '%s' (slot %u)", topic,
             (unsigned)(s_handler_count - 1));
    return ESP_OK;
}

esp_err_t raf_com_cmd_set_subscribe_fn(raf_com_cmd_subscribe_fn_t fn,
                                       void *ctx)
{
    s_sub_fn  = fn;
    s_sub_ctx = ctx;

    if (s_started && fn != NULL) {
        s_need_sub = true;
    }
    return ESP_OK;
}

esp_err_t raf_com_cmd_start(void)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_started) {
        return ESP_ERR_INVALID_STATE;
    }

    /* Queue depth from config, capped to avoid excessive RAM usage. */
    raf_com_cfg_t cfg;
    const esp_err_t cfg_err = raf_com_get_config_copy(&cfg);
    int depth = (cfg_err == ESP_OK) ? cfg.buffer.cmd_queue_depth : 8;

    if (depth <= 0) {
        depth = 8;
    }
    if (depth > CMD_MAX_DEPTH) {
        depth = CMD_MAX_DEPTH;
    }

    s_queue = xQueueCreate((UBaseType_t)depth, sizeof(cmd_msg_t));
    if (s_queue == NULL) {
        ESP_LOGE(TAG, "failed to create queue");
        return ESP_ERR_NO_MEM;
    }

    s_running = true;
    s_started = true;

    if (xTaskCreate(cmd_task, "raf_cmd", CMD_TASK_STACK, NULL,
                    CMD_TASK_PRIO, &s_task) != pdPASS) {
        s_running = false;
        s_started = false;
        vQueueDelete(s_queue);
        s_queue = NULL;
        ESP_LOGE(TAG, "failed to create task");
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "start: queue depth %d", depth);
    return ESP_OK;
}

esp_err_t raf_com_cmd_stop(void)
{
    if (s_task == NULL) {
        s_started = false;
        return ESP_OK;
    }

    s_running = false;

    for (int i = 0; i < 20 && s_task != NULL; i++) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    if (s_task != NULL) {
        ESP_LOGW(TAG, "task did not stop within 1 s - force deleted");
        vTaskDelete(s_task);
        s_task = NULL;
    }

    s_started = false;
    ESP_LOGI(TAG, "stop");
    return ESP_OK;
}

esp_err_t raf_com_cmd_deinit(void)
{
    (void)raf_com_cmd_stop();

    if (s_queue != NULL) {
        vQueueDelete(s_queue);
        s_queue = NULL;
    }

    s_ready         = false;
    s_handler_count = 0;
    s_sub_fn        = NULL;
    s_sub_ctx       = NULL;
    s_need_sub      = false;

    return ESP_OK;
}

/* ============================================================
 * Called from MQTT handler (B1: non-blocking)
 * ============================================================ */
esp_err_t raf_com_cmd_queue_push(const char *topic, int topic_len,
                                 const char *data, int data_len)
{
    if (s_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (topic == NULL || topic_len <= 0 || data_len < 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (topic_len >= RAF_COM_CMD_TOPIC_MAX ||
        data_len >= RAF_COM_CMD_DATA_MAX) {
        stats_inc(&s_stats.rejected);
        return ESP_ERR_INVALID_SIZE;
    }
    if (data_len > 0 && data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    cmd_msg_t m;
    memset(&m, 0, sizeof(m));
    memcpy(m.topic, topic, (size_t)topic_len);
    if (data_len > 0) {
        memcpy(m.data, data, (size_t)data_len);
    }
    m.len = (size_t)data_len;

    if (xQueueSend(s_queue, &m, 0) != pdTRUE) {
        stats_inc(&s_stats.dropped_full);
        ESP_LOGW(TAG, "queue full - command dropped");
        return ESP_ERR_NO_MEM;
    }

    stats_inc(&s_stats.received);
    return ESP_OK;
}

raf_com_cmd_stats_t raf_com_cmd_get_stats(void)
{
    raf_com_cmd_stats_t out;

    portENTER_CRITICAL(&s_mux);
    out = s_stats;
    portEXIT_CRITICAL(&s_mux);

    return out;
}
