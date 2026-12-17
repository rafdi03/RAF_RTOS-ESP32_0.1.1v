/*
 * raf_com_netmgr.c
 *
 *  RAF Com - Network Manager (Phase 2c)
 *
 *  This is the only place in the project allowed to call esp_wifi_connect()
 *  and compute retry/backoff timing.
 *
 *  Event bus subscribers only call xEventGroupSetBits() - under 100 us,
 *  no logging, no I/O (B1). All decisions are made inside the netmgr task.
 *
 *  Stop note:
 *    The task exits via the s_stop flag (not an external vTaskDelete) so no
 *    mutex or queue is left locked. Only if it still does not stop within
 *    1 second is it force-deleted and logged.
 */

#include "raf_com_netmgr.h"

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"

#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi.h"

#include "raf_com_event.h"

static const char *TAG = "RAF_NETMGR";

/* Priority 3 = RAF_PRIO_MID: above application polling tasks, below
 * the IDF WiFi stack. Do not raise without measuring (R6). */
#define NETMGR_TASK_STACK   3072
#define NETMGR_TASK_PRIO    3
#define NETMGR_POLL_MS      200
#define CONNECT_TIMEOUT_MS  15000
#define BACKOFF_MAX_MS      60000
#define DEFAULT_BACKOFF_MS  2000

#define BIT_WIFI_STARTED (1u << 0)
#define BIT_WIFI_UP      (1u << 1)
#define BIT_WIFI_DOWN    (1u << 2)
#define BIT_ALL          (BIT_WIFI_STARTED | BIT_WIFI_UP | BIT_WIFI_DOWN)

static EventGroupHandle_t s_eg   = NULL;
static TaskHandle_t       s_task = NULL;
static volatile bool      s_stop = false;

/* Written in subscriber, read in task. Atomic enough for a 32-bit value. */
static volatile uint32_t  s_last_reason = 0;

static uint32_t s_backoff_base_ms = DEFAULT_BACKOFF_MS;
static uint32_t s_retry_max       = 0;
static bool     s_retry_warned    = false;

static portMUX_TYPE             s_mux = portMUX_INITIALIZER_UNLOCKED;
static raf_com_netmgr_status_t  s_status;

static inline uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

/* ============================================================
 * Event bus subscribers - MUST be < 100 us (B1)
 * ============================================================ */
static void on_wifi_started(const raf_com_event_msg_t *ev, void *ctx)
{
    (void)ev;
    (void)ctx;
    xEventGroupSetBits(s_eg, BIT_WIFI_STARTED);
}

static void on_wifi_up(const raf_com_event_msg_t *ev, void *ctx)
{
    (void)ev;
    (void)ctx;
    xEventGroupSetBits(s_eg, BIT_WIFI_UP);
}

static void on_wifi_down(const raf_com_event_msg_t *ev, void *ctx)
{
    (void)ctx;
    s_last_reason = ev->value;
    xEventGroupSetBits(s_eg, BIT_WIFI_DOWN);
}

/* ============================================================
 * State helpers
 * ============================================================ */
static void state_set(raf_com_net_state_t st)
{
    portENTER_CRITICAL(&s_mux);
    s_status.state          = st;
    s_status.state_since_ms = now_ms();
    s_status.online         = (st == RAF_NET_ONLINE);
    portEXIT_CRITICAL(&s_mux);
}

/* MUST be called with s_mux held. */
static uint32_t backoff_next_locked(void)
{
    uint32_t b = s_status.backoff_ms;

    if (b == 0) {
        return s_backoff_base_ms;
    }
    if (b >= BACKOFF_MAX_MS) {
        return BACKOFF_MAX_MS;
    }

    b *= 2u;
    if (b > BACKOFF_MAX_MS) {
        b = BACKOFF_MAX_MS;
    }
    return b;
}

/* The ONLY place where esp_wifi_connect() is called. */
static void net_connect(const char *why)
{
    const esp_err_t err = esp_wifi_connect();

    if (err == ESP_OK) {
        uint32_t attempt;

        portENTER_CRITICAL(&s_mux);
        s_status.retry_count++;
        attempt = s_status.retry_count;
        portEXIT_CRITICAL(&s_mux);

        state_set(RAF_NET_CONNECTING);

        ESP_LOGI(TAG, "connect (%s) attempt #%lu",
                 why, (unsigned long)attempt);

        if (s_retry_max > 0 && attempt > s_retry_max && !s_retry_warned) {
            s_retry_warned = true;
            ESP_LOGW(TAG,
                     "retry_max=%lu exceeded - KEEPING retries up to max %d ms",
                     (unsigned long)s_retry_max, BACKOFF_MAX_MS);
        }
        return;
    }

    uint32_t backoff;

    portENTER_CRITICAL(&s_mux);
    s_status.backoff_ms = backoff_next_locked();
    backoff = s_status.backoff_ms;
    portEXIT_CRITICAL(&s_mux);

    state_set(RAF_NET_BACKOFF);

    ESP_LOGW(TAG, "esp_wifi_connect failed (%s), backoff %lu ms",
             esp_err_to_name(err), (unsigned long)backoff);
}

/* ============================================================
 * Task - state machine
 * ============================================================ */
static void netmgr_task(void *arg)
{
    (void)arg;

    ESP_LOGI(TAG, "task running (prio=%d, stack=%d)",
             NETMGR_TASK_PRIO, NETMGR_TASK_STACK);

    while (!s_stop) {
        const EventBits_t bits =
            xEventGroupWaitBits(s_eg, BIT_ALL, pdTRUE, pdFALSE,
                                pdMS_TO_TICKS(NETMGR_POLL_MS));

        if (s_stop) {
            break;
        }

        if ((bits & BIT_WIFI_STARTED) != 0) {
            ESP_LOGI(TAG, "STA driver ready - initial connect");
            net_connect("initial");
        }

        if ((bits & BIT_WIFI_UP) != 0) {
            portENTER_CRITICAL(&s_mux);
            s_status.retry_count = 0;
            s_status.backoff_ms  = 0;
            /* last_reason is intentionally NOT cleared: useful to diagnose
             * why the link dropped earlier after the device recovers. */
            portEXIT_CRITICAL(&s_mux);

            state_set(RAF_NET_ONLINE);
            s_retry_warned = false;

            ESP_LOGI(TAG, "NET_UP");
            (void)raf_com_event_publish(RAF_EV_NET_UP, 0);
        }

        if ((bits & BIT_WIFI_DOWN) != 0) {
            const uint32_t reason  = s_last_reason;
            uint32_t       backoff;

            portENTER_CRITICAL(&s_mux);
            s_status.last_reason = (int32_t)reason;
            s_status.backoff_ms  = backoff_next_locked();
            backoff              = s_status.backoff_ms;
            portEXIT_CRITICAL(&s_mux);

            state_set(RAF_NET_BACKOFF);

            ESP_LOGW(TAG, "NET_DOWN reason=%lu, retrying in %lu ms",
                     (unsigned long)reason, (unsigned long)backoff);
            (void)raf_com_event_publish(RAF_EV_NET_DOWN, reason);
        }

        /* Timeout / retry schedule based on current state. */
        raf_com_net_state_t st;
        uint32_t            since;
        uint32_t            backoff_ms;

        portENTER_CRITICAL(&s_mux);
        st         = s_status.state;
        since      = s_status.state_since_ms;
        backoff_ms = s_status.backoff_ms;
        portEXIT_CRITICAL(&s_mux);

        const uint32_t elapsed = now_ms() - since;

        if (st == RAF_NET_CONNECTING && elapsed >= CONNECT_TIMEOUT_MS) {
            uint32_t backoff;

            portENTER_CRITICAL(&s_mux);
            s_status.backoff_ms = backoff_next_locked();
            backoff             = s_status.backoff_ms;
            portEXIT_CRITICAL(&s_mux);

            state_set(RAF_NET_BACKOFF);

            ESP_LOGW(TAG, "connect timeout %d ms, backoff %lu ms",
                     CONNECT_TIMEOUT_MS, (unsigned long)backoff);
        } else if (st == RAF_NET_BACKOFF && elapsed >= backoff_ms) {
            net_connect("retry");
        }
    }

    ESP_LOGI(TAG, "task stopped");
    s_task = NULL;
    vTaskDelete(NULL);
}

/* ============================================================
 * Lifecycle
 * ============================================================ */
esp_err_t raf_com_netmgr_init(const raf_com_cfg_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!cfg->wifi.enabled) {
        ESP_LOGI(TAG, "disabled (wifi.enabled=false)");
        return ESP_OK;
    }
    if (s_eg != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    s_eg = xEventGroupCreate();
    if (s_eg == NULL) {
        ESP_LOGE(TAG, "failed to create event group");
        return ESP_ERR_NO_MEM;
    }

    s_backoff_base_ms = (cfg->wifi.retry_delay_ms > 0)
                            ? (uint32_t)cfg->wifi.retry_delay_ms
                            : DEFAULT_BACKOFF_MS;
    if (s_backoff_base_ms > BACKOFF_MAX_MS) {
        s_backoff_base_ms = BACKOFF_MAX_MS;
    }

    s_retry_max    = (cfg->wifi.retry_max > 0) ? (uint32_t)cfg->wifi.retry_max
                                               : 0;
    s_retry_warned = false;

    memset(&s_status, 0, sizeof(s_status));
    s_status.state          = RAF_NET_IDLE;
    s_status.state_since_ms = now_ms();

    ESP_RETURN_ON_ERROR(
        raf_com_event_subscribe(RAF_EV_WIFI_STARTED, on_wifi_started, NULL),
        TAG, "subscribe WIFI_STARTED");
    ESP_RETURN_ON_ERROR(
        raf_com_event_subscribe(RAF_EV_WIFI_UP, on_wifi_up, NULL),
        TAG, "subscribe WIFI_UP");
    ESP_RETURN_ON_ERROR(
        raf_com_event_subscribe(RAF_EV_WIFI_DOWN, on_wifi_down, NULL),
        TAG, "subscribe WIFI_DOWN");

    ESP_LOGI(TAG, "init: initial backoff %lu ms, max %d ms, retry_max %lu",
             (unsigned long)s_backoff_base_ms, BACKOFF_MAX_MS,
             (unsigned long)s_retry_max);
    return ESP_OK;
}

esp_err_t raf_com_netmgr_start(void)
{
    if (s_eg == NULL) {
        return ESP_OK;          /* WiFi disabled in config */
    }
    if (s_task != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    s_stop         = false;
    s_retry_warned = false;

    portENTER_CRITICAL(&s_mux);
    s_status.state          = RAF_NET_IDLE;
    s_status.state_since_ms = now_ms();
    s_status.retry_count    = 0;
    s_status.backoff_ms     = 0;
    s_status.last_reason    = 0;
    s_status.online         = false;
    portEXIT_CRITICAL(&s_mux);

    if (xTaskCreate(netmgr_task, "raf_netmgr", NETMGR_TASK_STACK, NULL,
                    NETMGR_TASK_PRIO, &s_task) != pdPASS) {
        s_task = NULL;
        ESP_LOGE(TAG, "failed to create task");
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "start: netmgr sole owner of connection state");
    return ESP_OK;
}

esp_err_t raf_com_netmgr_stop(void)
{
    if (s_eg == NULL || s_task == NULL) {
        return ESP_OK;
    }

    s_stop = true;

    for (int i = 0; i < 20 && s_task != NULL; i++) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    if (s_task != NULL) {
        ESP_LOGW(TAG, "task did not stop within 1 s - force deleted");
        vTaskDelete(s_task);
        s_task = NULL;
    }

    xEventGroupClearBits(s_eg, BIT_ALL);

    ESP_LOGI(TAG, "stop");
    return ESP_OK;
}

esp_err_t raf_com_netmgr_deinit(void)
{
    if (s_eg == NULL) {
        return ESP_OK;
    }

    (void)raf_com_netmgr_stop();

    vEventGroupDelete(s_eg);
    s_eg = NULL;

    return ESP_OK;
}

bool raf_com_netmgr_is_online(void)
{
    bool online;

    portENTER_CRITICAL(&s_mux);
    online = s_status.online;
    portEXIT_CRITICAL(&s_mux);

    return online;
}

raf_com_netmgr_status_t raf_com_netmgr_get_status(void)
{
    raf_com_netmgr_status_t out;

    portENTER_CRITICAL(&s_mux);
    out = s_status;
    portEXIT_CRITICAL(&s_mux);

    return out;
}
