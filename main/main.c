/*
 * main.c
 *
 *  RAF Framework - Contoh Aplikasi Minimal
 *
 *  Menunjukkan pola wajib:
 *     raf_init() -> raf_app_register_modules() -> raf_start()
 *
 *  Modul demo:
 *    - demo     : init ring buffer (init-only, tanpa task)
 *    - producer : kirim {seq, timestamp} ke ring buffer tiap 100 ms
 *    - consumer : ambil dari ring buffer tiap 50 ms
 *    - monitor  : cetak statistik scheduler tiap 10 s
 */

#include "raf_core.h"
#include "raf_app.h"
#include "raf_utils.h"
#include "raf_com.h"
#include "app_config.h"
#include "esp_log.h"

#if APP_ENABLE_INIT_SELFTEST || APP_ENABLE_EVENT_SELFTEST
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

static const char *TAG = "MAIN";

/* ============================================================
 * Jembatan config -> framework.
 * app_config.h hanya dibaca di sini; raf_com tetap generic.
 * ============================================================ */
static const raf_com_cfg_t s_com_cfg = {
    .device_id    = APP_DEVICE_ID,
    .device_model = APP_DEVICE_MODEL,
    .fw_version   = APP_FW_VERSION,
    .wifi = {
        .enabled        = APP_ENABLE_WIFI,
        .ssid           = APP_WIFI_SSID,
        .password       = APP_WIFI_PASSWORD,
        .retry_max      = APP_WIFI_RETRY_MAX,
        .retry_delay_ms = APP_WIFI_RETRY_DELAY_MS,
    },
    .mqtt = {
        .uri         = APP_MQTT_URI,
        .user        = APP_MQTT_USER,
        .pass        = APP_MQTT_PASS,
        .keepalive_s = APP_MQTT_KEEPALIVE_S,
        .lwt_topic   = APP_MQTT_LWT_TOPIC,
        .lwt_online  = APP_MQTT_LWT_ONLINE,
        .lwt_offline = APP_MQTT_LWT_OFFLINE,
    },
    .buffer = {
        .buffer_bytes    = BUFFER_SIZE_BYTES,
        .ttl_ms          = BUFFER_TTL_MS,
        .cmd_queue_depth = CMD_QUEUE_DEPTH,
    },
};

/* ============================================================
 * Modul 1: demo (init-only)
 * ============================================================ */
static esp_err_t demo_init(void)
{
    return raf_ringbuf_init(0);      /* 0 = ukuran default 2048 byte */
}

/* ============================================================
 * Modul 2: producer
 * ============================================================ */
static void producer_task(void *arg)
{
    (void)arg;

    static uint32_t seq = 0;

    struct {
        uint32_t seq;
        uint32_t timestamp_ms;
    } msg = { .seq = seq, .timestamp_ms = (uint32_t)(esp_timer_get_time() / 1000) };

    /* Non-blocking: jangan pernah menahan scheduler di dalam callback */
    if (raf_ringbuf_send(&msg, sizeof(msg), 0)) {
        seq++;
    }
}

/* ============================================================
 * Modul 3: consumer
 * ============================================================ */
static void consumer_task(void *arg)
{
    (void)arg;

    static uint32_t received = 0;

    size_t len = 0;
    void  *item = raf_ringbuf_receive(&len, 0);

    if (item == NULL) return;

    if (len == sizeof(uint32_t) * 2) {
        const uint32_t *v = (const uint32_t *)item;
        received++;

        if ((received % 50) == 0) {
            ESP_LOGI(TAG, "consumer: %lu item, seq=%lu ts=%lu ms",
                     (unsigned long)received,
                     (unsigned long)v[0], (unsigned long)v[1]);
        }
    }

    raf_ringbuf_free(item);          /* WAJIB */
}

/* ============================================================
 * Modul 4: monitor
 * ============================================================ */
static void monitor_task(void *arg)
{
    (void)arg;

    raf_print_stats();
    raf_ringbuf_print_stats();
}

/* ============================================================
 * Tabel modul - urutan = urutan init
 * ============================================================ */
static const raf_module_t s_modules[] = {
    {
        .name     = "demo",
        .required = true,
        .init     = demo_init,
        /* .task.callback == NULL -> init-only, tidak ada task */
    },
    {
        .name     = "producer",
        .required = true,
        .task = {
            .name            = "producer",
            .period_ms       = 100,
            .priority        = RAF_PRIO_MID,
            .core            = RAF_CORE_ANY,
            .callback        = producer_task,
            .enabled_on_boot = true,
        },
    },
    {
        .name     = "consumer",
        .required = true,
        .task = {
            .name            = "consumer",
            .period_ms       = 50,
            .phase_ms        = 20,
            .deadline_ms     = 40,
            .priority        = RAF_PRIO_MID,
            .core            = RAF_CORE_ANY,
            .callback        = consumer_task,
            .enabled_on_boot = true,
        },
    },
    {
        .name     = "monitor",
        .required = false,
        .task = {
            .name            = "monitor",
            .period_ms       = 10000,
            .phase_ms        = 5000,
            .priority        = RAF_PRIO_LOW,
            .core            = RAF_CORE_ANY,
            .callback        = monitor_task,
            .enabled_on_boot = true,
        },
    },
};

/* ============================================================
 * SELF-TEST - dijalankan hanya bila flag di app_config.h = 1.
 * Aman: config invalid TIDAK mengubah state (kontrak Fase 1).
 * ============================================================ */
#if APP_ENABLE_INIT_SELFTEST
static void run_init_selftest(void)
{
    ESP_LOGI(TAG, "[selftest] validasi raf_com_init");

    esp_err_t e = raf_com_init(NULL);
    ESP_LOGI(TAG, "[selftest] init(NULL)              -> %s",
             esp_err_to_name(e));

    raf_com_cfg_t bad;
    memset(&bad, 0, sizeof(bad));
    e = raf_com_init(&bad);
    ESP_LOGI(TAG, "[selftest] init(cfg kosong)        -> %s",
             esp_err_to_name(e));

    bad = s_com_cfg;
    bad.wifi.ssid = "";
    e = raf_com_init(&bad);
    ESP_LOGI(TAG, "[selftest] init(ssid kosong)       -> %s",
             esp_err_to_name(e));

    bad = s_com_cfg;
    bad.mqtt.keepalive_s = 0;
    e = raf_com_init(&bad);
    ESP_LOGI(TAG, "[selftest] init(keepalive 0)       -> %s",
             esp_err_to_name(e));

    e = raf_com_event_publish(RAF_EV_NET_UP, 0);
    ESP_LOGI(TAG, "[selftest] publish sebelum start   -> %s",
             esp_err_to_name(e));

    ESP_LOGI(TAG, "[selftest] state akhir = %d (harap 0 = UNINITIALIZED)",
             (int)raf_com_get_state());
}
#endif

#if APP_ENABLE_EVENT_SELFTEST
static volatile uint32_t s_evt_fast_count = 0;
static volatile uint32_t s_evt_slow_count = 0;

static void selftest_fast_cb(const raf_com_event_msg_t *ev, void *ctx)
{
    (void)ev;
    (void)ctx;
    s_evt_fast_count++;              /* contoh callback B1 yang benar */
}

static void selftest_slow_cb(const raf_com_event_msg_t *ev, void *ctx)
{
    (void)ev;
    (void)ctx;
    vTaskDelay(2);                   /* SENGAJA melanggar B1 */
    s_evt_slow_count++;
}

static void selftest_subscribe(void)
{
    const esp_err_t a =
        raf_com_event_subscribe(RAF_EV_NET_UP, selftest_fast_cb, NULL);
    const esp_err_t b =
        raf_com_event_subscribe(RAF_EV_HEALTH_WARN, selftest_slow_cb, NULL);

    ESP_LOGI(TAG, "[selftest] subscribe -> %s / %s",
             esp_err_to_name(a), esp_err_to_name(b));
}

static void selftest_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(200));

    uint32_t sent = 0;
    uint32_t failed = 0;

    /* 10 event tiap tick, 100 tick = 1000 event/detik selama 1 detik. */
    for (int tick = 0; tick < 100; tick++) {
        for (int k = 0; k < 10; k++) {
            if (raf_com_event_publish(RAF_EV_NET_UP, sent) == ESP_OK) {
                sent++;
            } else {
                failed++;
            }
        }
        vTaskDelay(1);
    }

    /* Pemicu 1 event ke subscriber lambat (deteksi pelanggaran B1). */
    (void)raf_com_event_publish(RAF_EV_HEALTH_WARN, 1);
    vTaskDelay(pdMS_TO_TICKS(100));

    raf_com_event_stats_t st;
    if (!raf_com_event_get_stats(&st)) {
        ESP_LOGE(TAG, "[selftest] statistik tidak tersedia");
        vTaskDelete(NULL);
        return;
    }

    ESP_LOGI(TAG, "[selftest] published=%lu dropped=%lu dispatched=%lu",
             (unsigned long)st.published,
             (unsigned long)st.queue_dropped,
             (unsigned long)st.dispatched);
    ESP_LOGI(TAG, "[selftest] fast_cb=%lu (harap 1000) slow_cb=%lu (harap 1)",
             (unsigned long)s_evt_fast_count,
             (unsigned long)s_evt_slow_count);
    ESP_LOGI(TAG, "[selftest] slow_callbacks=%lu (harap >=1) high_water=%lu",
             (unsigned long)st.slow_callbacks,
             (unsigned long)st.queue_high_water);

    const bool ok = (sent == 1000) && (failed == 0) &&
                    (st.queue_dropped == 0) &&
                    (s_evt_fast_count == 1000) &&
                    (s_evt_slow_count == 1) &&
                    (st.slow_callbacks >= 1);

    ESP_LOGI(TAG, "[selftest] HASIL: %s", ok ? "LULUS" : "GAGAL");

    raf_com_event_dump_recent();
    vTaskDelete(NULL);
}

static void selftest_run(void)
{
    if (xTaskCreate(selftest_task, "raf_test", 4096, NULL, 1, NULL) != pdPASS) {
        ESP_LOGE(TAG, "[selftest] gagal membuat task");
    }
}
#endif

void app_main(void)
{
    ESP_LOGI(TAG, "RAF Framework boot");

#if APP_ENABLE_INIT_SELFTEST
    run_init_selftest();          /* config invalid tidak merusak state */
#endif

    /* raf_com_init HARUS sebelum raf_init: modul aplikasi mendaftarkan
     * command handler saat raf_app_register_modules() berjalan. */
    ESP_ERROR_CHECK(raf_com_init(&s_com_cfg));

#if APP_ENABLE_EVENT_SELFTEST
    selftest_subscribe();         /* subscribe hanya sebelum start */
#endif

    ESP_ERROR_CHECK(raf_init());

    ESP_ERROR_CHECK(raf_app_register_modules(
        s_modules, sizeof(s_modules) / sizeof(s_modules[0])));

    ESP_ERROR_CHECK(raf_start());

    /* Fase 2a: event bus aktif. WiFi/MQTT/GSM menyusul di fase
     * berikutnya dan akan di-start dari sini juga. */
    ESP_ERROR_CHECK(raf_com_start());

#if APP_ENABLE_EVENT_SELFTEST
    selftest_run();
#endif

    ESP_LOGI(TAG, "RAF running - %u task aktif",
             (unsigned)raf_get_task_count());
}
