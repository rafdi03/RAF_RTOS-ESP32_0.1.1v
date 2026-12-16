/*
 * main.c
 *
 *  RAF Framework - Boot Wrapper
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 *
 *  Membaca konfigurasi dari app_config.h ke raf_app_cfg_t lalu
 *  memanggil raf_app_boot(). Seluruh modul, task, dan interrupt
 *  dikelola di components/raf_app dan components/raf_modules.
 */

#include "raf_core.h"
#include "raf_app.h"
#include "raf_com.h"
#include "app_config.h"
#include "esp_log.h"

#if APP_ENABLE_INIT_SELFTEST || APP_ENABLE_EVENT_SELFTEST || APP_ENABLE_COM_SELFTEST
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

static const char *TAG = "MAIN";

static const raf_app_cfg_t s_app_cfg = {
    .com = {
        .enabled      = APP_ENABLE_COM,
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
            .enabled     = APP_ENABLE_MQTT,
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
            .enabled         = APP_ENABLE_HEALTH,
            .topic           = APP_TOPIC_HEALTH,
            .qos             = 0,
            .period_ms       = PERIOD_HEALTH_MS,
            .warn_heap_bytes = APP_HEAP_MIN_WARN_BYTES,
        },
        .uart = {
            .enabled         = APP_ENABLE_UART,
            .port_num        = UART_PORT_NUM,
            .tx_pin          = PIN_UART_TX,
            .rx_pin          = PIN_UART_RX,
            .baud            = UART_BAUD,
        },
        .can = {
            .enabled         = APP_ENABLE_CAN,
            .tx_pin          = PIN_CAN_TX,
            .rx_pin          = PIN_CAN_RX,
            .bitrate_kbps    = CAN_BITRATE_KBPS,
            .tx_id           = CAN_TX_ID,
            .rx_id           = CAN_RX_ID,
        },
    },
#if RAF_HAS_MOD_RELAY
    .relay = {
        .pin          = PIN_RELAY,
        .active_level = RELAY_ACTIVE_LEVEL,
    },
    .topic_relay_state = APP_TOPIC_RELAY,
    .topic_relay_cmd   = APP_TOPIC_CMD_RELAY,
#endif
#if RAF_HAS_MOD_IMU
    .imu = {
        .i2c_port = I2C_PORT_IMU,
        .sda_pin  = PIN_IMU_SDA,
        .scl_pin  = PIN_IMU_SCL,
        .i2c_addr = IMU_I2C_ADDR,
    },
    .imu_alert_g = IMU_ALERT_G,
    .topic_imu   = APP_TOPIC_IMU,
#endif
#if RAF_HAS_MOD_LCD
    .lcd = {
        .i2c_port = I2C_PORT_LCD,
        .sda_pin  = PIN_LCD_SDA,
        .scl_pin  = PIN_LCD_SCL,
        .i2c_addr = LCD_I2C_ADDR,
    },
#endif
};

#if APP_ENABLE_INIT_SELFTEST
static const raf_com_cfg_t s_com_cfg = {
    .enabled      = true,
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
        .enabled     = true,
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
        .enabled         = true,
        .topic           = APP_TOPIC_HEALTH,
        .qos             = 0,
        .period_ms       = PERIOD_HEALTH_MS,
        .warn_heap_bytes = APP_HEAP_MIN_WARN_BYTES,
    },
};
#endif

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

    ESP_ERROR_CHECK(raf_app_boot(&s_app_cfg));

#if APP_ENABLE_EVENT_SELFTEST
    selftest_subscribe();
    selftest_run();
#endif

#if APP_ENABLE_COM_SELFTEST
    (void)raf_com_cmd_register("device/test/cmd", com_selftest_cmd_cb, NULL);
    if (xTaskCreate(com_selftest_task, "raf_com_test", 4096, NULL, 1,
                    NULL) != pdPASS) {
        ESP_LOGE(TAG, "[com-selftest] gagal membuat task");
    }
#endif

    ESP_LOGI(TAG, "RAF running - %u task aktif",
             (unsigned)raf_get_task_count());
}
