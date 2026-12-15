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
#include "mod_relay.h"
#include "mod_imu.h"
#include "mod_lcd.h"
#include "mod_uart.h"
#include "esp_log.h"

#if APP_ENABLE_INIT_SELFTEST || APP_ENABLE_EVENT_SELFTEST || APP_ENABLE_COM_SELFTEST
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
    .health = {
        .topic           = APP_TOPIC_HEALTH,
        .qos             = 0,
        .period_ms       = PERIOD_HEALTH_MS,
        .warn_heap_bytes = APP_HEAP_MIN_WARN_BYTES,
    },
};

/* ============================================================
 * Modul monitor: cetak statistik scheduler & status modul tiap 10 detik
 * ============================================================ */
static void monitor_task(void *arg)
{
    (void)arg;

    ESP_LOGI(TAG, "module health: relay=%d imu=%d lcd=%d uart=%d",
             mod_relay_is_healthy() ? 1 : 0,
             mod_imu_is_healthy() ? 1 : 0,
             mod_lcd_is_healthy() ? 1 : 0,
             mod_uart_is_healthy() ? 1 : 0);
    raf_print_stats();
}

/* ============================================================
 * Tabel modul - urutan = urutan init
 * ============================================================ */
static const raf_module_t s_modules[] = {
    {
        .name     = "relay",
        .required = true,
        .init     = mod_relay_init,
        .task = {
            .name            = "relay",
            .period_ms       = PERIOD_RELAY_MS,
            .phase_ms        = 50,
            .deadline_ms     = 200,
            .priority        = RAF_PRIO_HIGH,
            .core            = RAF_CORE_ANY,
            .stack_size      = 4096,
            .callback        = mod_relay_task,
            .enabled_on_boot = true,
        },
    },
    {
        .name     = "imu",
        .required = false,
        .init     = mod_imu_init,
        .task = {
            .name            = "imu",
            .period_ms       = PERIOD_IMU_MS,
            .phase_ms        = 100,
            .deadline_ms     = 50,
            .priority        = RAF_PRIO_MID,
            .core            = RAF_CORE_ANY,
            .stack_size      = 4096,
            .callback        = mod_imu_task,
            .enabled_on_boot = true,
        },
    },
    {
        .name     = "lcd",
        .required = false,
        .init     = mod_lcd_init,
        .task = {
            .name            = "lcd",
            .period_ms       = PERIOD_LCD_MS,
            .phase_ms        = 150,
            .deadline_ms     = 200,
            .priority        = RAF_PRIO_LOW,
            .core            = RAF_CORE_ANY,
            .stack_size      = 4096,
            .callback        = mod_lcd_task,
            .enabled_on_boot = true,
        },
    },
    {
        .name     = "uart",
        .required = true,
        .init     = mod_uart_init,
        .task = {
            .name            = "uart",
            .period_ms       = PERIOD_UART_MS,
            .phase_ms        = 200,
            .deadline_ms     = 40,
            .priority        = RAF_PRIO_MID,
            .core            = RAF_CORE_ANY,
            .stack_size      = 4096,
            .callback        = mod_uart_task,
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
            .stack_size      = 3072,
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

/* ============================================================
 * SELF-TEST Fase 3b (buffer) + 3c (command)
 *
 * Menguji mekanisme tanpa MQTT:
 *   - overflow membuang item tertua
 *   - payload terlalu panjang ditolak
 *   - flush memanggil sink sampai queue kosong
 *   - command masuk queue lalu handler dipanggil dari task raf_cmd
 * ============================================================ */
#if APP_ENABLE_COM_SELFTEST
static volatile uint32_t s_com_cmd_hits  = 0;
static volatile uint32_t s_com_sink_hits = 0;

static void com_selftest_cmd_cb(const char *topic, const char *data,
                                size_t len, void *arg)
{
    (void)topic;
    (void)data;
    (void)len;
    (void)arg;
    s_com_cmd_hits++;
}

static esp_err_t com_selftest_sink(const char *topic, const char *data,
                                   int len, int qos, void *ctx)
{
    (void)topic;
    (void)data;
    (void)len;
    (void)qos;
    (void)ctx;
    s_com_sink_hits++;
    return ESP_OK;
}

static void com_selftest_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(300));

    const size_t cap = raf_com_buffer_capacity();
    ESP_LOGI(TAG, "[com-selftest] kapasitas buffer = %u entri",
             (unsigned)cap);

    /* 1. Overflow: isi melebihi kapasitas. */
    for (uint32_t i = 0; i < (uint32_t)cap + 5; i++) {
        (void)raf_com_buffer_push("device/test/buf", "{\"n\":1}", 1);
    }

    raf_com_buffer_stats_t st = raf_com_buffer_get_stats();
    const bool overflow_ok = (st.dropped_overflow >= 5) &&
                             (st.count == (uint32_t)cap);
    ESP_LOGI(TAG, "[com-selftest] overflow: dropped=%lu count=%lu/%u",
             (unsigned long)st.dropped_overflow, (unsigned long)st.count,
             (unsigned)cap);

    /* 2. Payload terlalu panjang harus ditolak, bukan dipotong diam-diam. */
    char big[RAF_COM_BUF_DATA_MAX + 8];
    memset(big, 'x', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';

    const esp_err_t big_err = raf_com_buffer_push("device/test/buf", big, 1);
    st = raf_com_buffer_get_stats();

    const bool reject_ok = (big_err == ESP_ERR_INVALID_SIZE) &&
                           (st.rejected == 1);
    ESP_LOGI(TAG, "[com-selftest] payload besar -> %s (rejected=%lu)",
             esp_err_to_name(big_err), (unsigned long)st.rejected);

    /* 3. Flush: pasang sink, semua item harus terkirim. */
    ESP_ERROR_CHECK(raf_com_buffer_set_sink(com_selftest_sink, NULL));
    raf_com_buffer_kick_flush();

    for (int i = 0; i < 60 && raf_com_buffer_count() > 0; i++) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    st = raf_com_buffer_get_stats();
    const bool flush_ok = (st.sent == (uint32_t)cap) &&
                          (st.count == 0) &&
                          (s_com_sink_hits == (uint32_t)cap);
    ESP_LOGI(TAG, "[com-selftest] flush: sent=%lu count=%lu sink=%lu",
             (unsigned long)st.sent, (unsigned long)st.count,
             (unsigned long)s_com_sink_hits);

    /* 4. Command: masuk queue, handler dipanggil task raf_cmd. */
    const char *cmd_topic = "device/test/cmd";
    const char *cmd_data  = "{\"on\":true}";

    const esp_err_t push_err =
        raf_com_cmd_queue_push(cmd_topic, (int)strlen(cmd_topic),
                               cmd_data, (int)strlen(cmd_data));

    for (int i = 0; i < 40 && s_com_cmd_hits == 0; i++) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    raf_com_cmd_stats_t cst = raf_com_cmd_get_stats();
    const bool cmd_ok = (push_err == ESP_OK) &&
                        (s_com_cmd_hits == 1) &&
                        (cst.dispatched == 1);
    ESP_LOGI(TAG, "[com-selftest] cmd: push=%s hits=%lu dispatched=%lu",
             esp_err_to_name(push_err), (unsigned long)s_com_cmd_hits,
             (unsigned long)cst.dispatched);

    const bool ok = overflow_ok && reject_ok && flush_ok && cmd_ok;
    ESP_LOGI(TAG, "[com-selftest] HASIL: %s", ok ? "LULUS" : "GAGAL");

    vTaskDelete(NULL);
}
#endif

void app_main(void)
{
    ESP_LOGI(TAG, "RAF Framework boot");

#if APP_ENABLE_INIT_SELFTEST
    run_init_selftest();          /* config invalid tidak merusak state */
#endif

    /* raf_com_init HARUS sebelum raf_init: modul aplikasi mendaftarkan
     * command handler saat raf_app_register_modules() berjalan.
     * Catatan keamanan: reboot via MQTT sengaja tidak didaftarkan di v1.0
     * pada broker publik (pakai UART fisik atau tombol). */
    ESP_ERROR_CHECK(raf_com_init(&s_com_cfg));

#if APP_ENABLE_EVENT_SELFTEST
    selftest_subscribe();         /* subscribe hanya sebelum start */
#endif

#if APP_ENABLE_COM_SELFTEST
    /* Handler harus didaftarkan sebelum raf_com_start(). */
    ESP_ERROR_CHECK(raf_com_cmd_register("device/test/cmd",
                                         com_selftest_cmd_cb, NULL));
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

#if APP_ENABLE_COM_SELFTEST
    if (xTaskCreate(com_selftest_task, "raf_com_test", 4096, NULL, 1,
                    NULL) != pdPASS) {
        ESP_LOGE(TAG, "[com-selftest] gagal membuat task");
    }
#endif

    ESP_LOGI(TAG, "RAF running - %u task aktif",
             (unsigned)raf_get_task_count());
}
