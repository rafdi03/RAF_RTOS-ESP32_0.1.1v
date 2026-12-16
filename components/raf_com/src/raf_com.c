/*
 * raf_com.c
 *
 *  RAF Com - Lifecycle
 *
 *  Fase 1 : validasi config, simpan config, status snapshot.
 *  Fase 2a: event bus (queue + task dispatcher) ikut hidup di start().
 *  Fase 2b: driver WiFi STA (raf_com_wifi.c) - hanya publish event.
 *  Fase 2c: netmgr (raf_com_netmgr.c) - pemilik tunggal reconnect.
 *  Fase 3b: offline buffer (raf_com_buffer.c) - bounded, sink terpisah.
 *  Fase 3c: command dispatcher (raf_com_cmd.c) - queue + task sendiri.
 *  Fase 3a: MQTT transport (raf_com_mqtt.c) - sink buffer + subscribe
 *          fn cmd, LWT, raf_com_publish() dengan fallback buffer.
 *
 *  Yang BELUM ada (fase berikutnya):
 *    - Fase 3d: health beacon
 *    - Fase 6 : HTTP diagnostic
 *
 *  Catatan desain:
 *    - raf_com_stop() sengaja INDEPENDEN dari raf_stop() (raf_core).
 *      Tidak ada lifecycle framework yang saling bergantung sebelum
 *      keduanya teruji di hardware.
 */

#include "raf_com.h"

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "raf_com_event.h"
#include "raf_com_netmgr.h"
#include "raf_com_wifi.h"
#include "raf_com_buffer.h"
#include "raf_com_cmd.h"
#include "raf_com_uart.h"
#include "raf_com_can.h"
#include "raf_com_link.h"

static const char *TAG = "RAF_COM";

static raf_com_cfg_t           s_cfg;
static volatile raf_com_state_t s_state = RAF_COM_STATE_UNINITIALIZED;
static SemaphoreHandle_t       s_lock        = NULL;
static int64_t                 s_init_time_us = 0;

/* ============================================================
 * Validation
 * ============================================================ */
static bool raf_com_str_valid(const char *s)
{
    return (s != NULL) && (s[0] != '\0');
}

static esp_err_t raf_com_validate(const raf_com_cfg_t *cfg)
{
    if (cfg == NULL) {
        ESP_LOGE(TAG, "cfg NULL");
        return ESP_ERR_INVALID_ARG;
    }
    if (!raf_com_str_valid(cfg->device_id)) {
        ESP_LOGE(TAG, "device_id kosong");
        return ESP_ERR_INVALID_ARG;
    }
    if (cfg->wifi.enabled) {
        if (!raf_com_str_valid(cfg->wifi.ssid)) {
            ESP_LOGE(TAG, "wifi.ssid kosong");
            return ESP_ERR_INVALID_ARG;
        }
        if (cfg->wifi.retry_max < 0 || cfg->wifi.retry_delay_ms < 0) {
            ESP_LOGE(TAG, "wifi retry negatif");
            return ESP_ERR_INVALID_ARG;
        }
    }
    if (cfg->mqtt.enabled) {
        if (!raf_com_str_valid(cfg->mqtt.uri)) {
            ESP_LOGE(TAG, "mqtt.uri kosong");
            return ESP_ERR_INVALID_ARG;
        }
        if (cfg->mqtt.keepalive_s <= 0) {
            ESP_LOGE(TAG, "mqtt.keepalive_s harus > 0");
            return ESP_ERR_INVALID_ARG;
        }
    }
    if (cfg->buffer.buffer_bytes == 0) {
        ESP_LOGE(TAG, "buffer.buffer_bytes = 0");
        return ESP_ERR_INVALID_ARG;
    }
    if (cfg->buffer.cmd_queue_depth <= 0) {
        ESP_LOGE(TAG, "buffer.cmd_queue_depth harus > 0");
        return ESP_ERR_INVALID_ARG;
    }
    if (cfg->health.enabled && !raf_com_str_valid(cfg->health.topic)) {
        ESP_LOGE(TAG, "health.topic kosong");
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

/* ============================================================
 * Lifecycle
 * ============================================================ */

esp_err_t raf_com_init(const raf_com_cfg_t *cfg)
{
    if (s_state != RAF_COM_STATE_UNINITIALIZED) {
        ESP_LOGE(TAG, "raf_com_init: state %d != UNINITIALIZED", (int)s_state);
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = raf_com_validate(cfg);
    if (err != ESP_OK) {
        /* State TETAP UNINITIALIZED: pemanggil boleh perbaiki config
         * lalu memanggil init lagi. Lihat kontrak di raf_com_types.h. */
        return err;
    }

    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        ESP_LOGE(TAG, "gagal membuat mutex");
        s_state = RAF_COM_STATE_ERROR;
        return ESP_ERR_NO_MEM;
    }

    /* Config disalin lebih awal: modul wifi/netmgr membacanya saat init. */
    memcpy(&s_cfg, cfg, sizeof(s_cfg));

    err = raf_com_event_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "event bus init gagal: %s", esp_err_to_name(err));
        vSemaphoreDelete(s_lock);
        s_lock  = NULL;
        s_state = RAF_COM_STATE_ERROR;
        return err;
    }

    /* Fase 2b: driver WiFi disiapkan (belum connect). */
    err = raf_com_wifi_init(&s_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "wifi init gagal: %s", esp_err_to_name(err));
        (void)raf_com_event_deinit();
        vSemaphoreDelete(s_lock);
        s_lock  = NULL;
        s_state = RAF_COM_STATE_ERROR;
        return err;
    }

    /* Fase 2c: daftarkan subscriber event bus (harus sebelum bus jalan). */
    err = raf_com_netmgr_init(&s_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "netmgr init gagal: %s", esp_err_to_name(err));
        (void)raf_com_wifi_deinit();
        (void)raf_com_event_deinit();
        vSemaphoreDelete(s_lock);
        s_lock  = NULL;
        s_state = RAF_COM_STATE_ERROR;
        return err;
    }

    /* Fase 3b: offline buffer. Hanya queue; task dibuat saat start. */
    err = raf_com_buffer_init(&s_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "buffer init gagal: %s", esp_err_to_name(err));
        (void)raf_com_netmgr_deinit();
        (void)raf_com_wifi_deinit();
        (void)raf_com_event_deinit();
        vSemaphoreDelete(s_lock);
        s_lock  = NULL;
        s_state = RAF_COM_STATE_ERROR;
        return err;
    }

    /* Fase 3c: command dispatcher. Subscribe MQTT_CONNECTED di sini,
     * jadi harus sebelum event bus jalan. */
    err = raf_com_cmd_init(&s_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "cmd init gagal: %s", esp_err_to_name(err));
        (void)raf_com_buffer_deinit();
        (void)raf_com_netmgr_deinit();
        (void)raf_com_wifi_deinit();
        (void)raf_com_event_deinit();
        vSemaphoreDelete(s_lock);
        s_lock  = NULL;
        s_state = RAF_COM_STATE_ERROR;
        return err;
    }

    err = raf_com_uart_init(&s_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart init gagal: %s", esp_err_to_name(err));
        (void)raf_com_cmd_deinit();
        (void)raf_com_buffer_deinit();
        (void)raf_com_netmgr_deinit();
        (void)raf_com_wifi_deinit();
        (void)raf_com_event_deinit();
        vSemaphoreDelete(s_lock);
        s_lock  = NULL;
        s_state = RAF_COM_STATE_ERROR;
        return err;
    }

    (void)raf_com_can_init(&s_cfg);

    err = raf_com_link_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "link init gagal: %s", esp_err_to_name(err));
        (void)raf_com_can_deinit();
        (void)raf_com_uart_deinit();
        (void)raf_com_cmd_deinit();
        (void)raf_com_buffer_deinit();
        (void)raf_com_netmgr_deinit();
        (void)raf_com_wifi_deinit();
        (void)raf_com_event_deinit();
        vSemaphoreDelete(s_lock);
        s_lock  = NULL;
        s_state = RAF_COM_STATE_ERROR;
        return err;
    }

    s_init_time_us = esp_timer_get_time();
    s_state        = RAF_COM_STATE_INITIALIZED;

    ESP_LOGI(TAG, "init OK - device='%s' model='%s' fw='%s'",
             s_cfg.device_id,
             (s_cfg.device_model != NULL) ? s_cfg.device_model : "-",
             (s_cfg.fw_version != NULL) ? s_cfg.fw_version : "-");
    ESP_LOGI(TAG, "init: event bus siap; %s; buffer+cmd siap; MQTT transport siap (Fase 3a)",
             s_cfg.wifi.enabled ? "driver WiFi siap" : "WiFi dimatikan");

    return ESP_OK;
}

esp_err_t raf_com_start(void)
{
    if (s_state != RAF_COM_STATE_INITIALIZED) {
        ESP_LOGE(TAG, "raf_com_start: state %d != INITIALIZED", (int)s_state);
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = raf_com_event_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "raf_com_start: event bus gagal: %s",
                 esp_err_to_name(err));
        return err;
    }

    /* Fase 3b: task flush offline buffer. */
    err = raf_com_buffer_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "raf_com_start: buffer gagal: %s",
                 esp_err_to_name(err));
        (void)raf_com_event_stop();
        return err;
    }

    /* Fase 3c: task dispatcher command. */
    err = raf_com_cmd_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "raf_com_start: cmd gagal: %s",
                 esp_err_to_name(err));
        (void)raf_com_buffer_stop();
        (void)raf_com_event_stop();
        return err;
    }

    /* Fase 2b: driver WiFi. Kegagalan di sini bukan kesalahan config,
     * jadi state tetap INITIALIZED dan start boleh dicoba lagi. */
    if (s_cfg.wifi.enabled) {
        err = raf_com_wifi_start();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "raf_com_start: wifi gagal: %s",
                     esp_err_to_name(err));
            (void)raf_com_cmd_stop();
            (void)raf_com_buffer_stop();
            (void)raf_com_event_stop();
            return err;
        }
    }

    /* Fase 2c: netmgr. Setelah ini, hanya netmgr yang mengatur connect. */
    err = raf_com_netmgr_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "raf_com_start: netmgr gagal: %s",
                 esp_err_to_name(err));
        (void)raf_com_cmd_stop();
        (void)raf_com_buffer_stop();
        (void)raf_com_wifi_stop();
        (void)raf_com_event_stop();
        return err;
    }

    /* Fase 3a: MQTT transport (butuh network, jadi hanya bila WiFi
     * aktif). Bind buffer sink + cmd subscribe fn. */
    if (s_cfg.wifi.enabled) {
        err = raf_com_mqtt_start();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "raf_com_start: mqtt gagal: %s",
                     esp_err_to_name(err));
            (void)raf_com_mqtt_stop();
            (void)raf_com_cmd_stop();
            (void)raf_com_buffer_stop();
            (void)raf_com_wifi_stop();
            (void)raf_com_netmgr_stop();
            (void)raf_com_event_stop();
            return err;
        }
    }

    /* Fase 3d: health beacon task. */
    err = raf_com_health_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "raf_com_start: health gagal: %s",
                 esp_err_to_name(err));
        (void)raf_com_health_stop();
        (void)raf_com_mqtt_stop();
        (void)raf_com_cmd_stop();
        (void)raf_com_buffer_stop();
        (void)raf_com_wifi_stop();
        (void)raf_com_netmgr_stop();
        (void)raf_com_event_stop();
        return err;
    }

    err = raf_com_uart_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "raf_com_start: uart gagal: %s",
                 esp_err_to_name(err));
        (void)raf_com_uart_stop();
        (void)raf_com_health_stop();
        (void)raf_com_mqtt_stop();
        (void)raf_com_cmd_stop();
        (void)raf_com_buffer_stop();
        (void)raf_com_wifi_stop();
        (void)raf_com_netmgr_stop();
        (void)raf_com_event_stop();
        return err;
    }

    (void)raf_com_can_start();

    err = raf_com_link_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "raf_com_start: link gagal: %s",
                 esp_err_to_name(err));
        (void)raf_com_link_stop();
        (void)raf_com_can_stop();
        (void)raf_com_uart_stop();
        (void)raf_com_health_stop();
        (void)raf_com_mqtt_stop();
        (void)raf_com_cmd_stop();
        (void)raf_com_buffer_stop();
        (void)raf_com_wifi_stop();
        (void)raf_com_netmgr_stop();
        (void)raf_com_event_stop();
        return err;
    }

    s_state = RAF_COM_STATE_RUNNING;

    ESP_LOGI(TAG, "start OK - state RUNNING (%s)",
             s_cfg.wifi.enabled
                 ? "event bus + buffer + cmd + wifi + netmgr + mqtt"
                 : "event bus + buffer + cmd");
    return ESP_OK;
}

esp_err_t raf_com_stop(void)
{
    if (s_state != RAF_COM_STATE_RUNNING &&
        s_state != RAF_COM_STATE_INITIALIZED) {
        ESP_LOGE(TAG, "raf_com_stop: state %d tidak bisa di-stop", (int)s_state);
        return ESP_ERR_INVALID_STATE;
    }

    /* Urutan penting:
     *   1. hentikan netmgr (tidak ada lagi yang memanggil connect)
     *   2. hentikan driver WiFi
     *   3. hentikan MQTT client (lepaskan binding buffer/cmd sink)
     *   4. hentikan task cmd + buffer (keduanya boleh publish event,
     *      jadi harus berhenti SEBELUM event bus dimatikan)
     *   4. hentikan event bus (setelah ini tidak ada publish)
     *   5. baru lepas resource (queue, driver, event group)
     */
    (void)raf_com_link_stop();
    (void)raf_com_can_stop();
    (void)raf_com_uart_stop();
    (void)raf_com_netmgr_stop();
    (void)raf_com_wifi_stop();
    (void)raf_com_mqtt_stop();
    (void)raf_com_cmd_stop();
    (void)raf_com_buffer_stop();
    (void)raf_com_health_stop();

    const esp_err_t err = raf_com_event_stop();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "raf_com_stop: event stop gagal: %s",
                 esp_err_to_name(err));
        return err;
    }

    (void)raf_com_link_deinit();
    (void)raf_com_can_deinit();
    (void)raf_com_uart_deinit();
    (void)raf_com_event_deinit();
    (void)raf_com_netmgr_deinit();
    (void)raf_com_wifi_deinit();
    (void)raf_com_cmd_deinit();
    (void)raf_com_buffer_deinit();

    s_state = RAF_COM_STATE_STOPPED;

    /* Mutex sengaja TIDAK dihapus: STOPPED terminal di v1.0, dan
     * menghindari race dengan pembaca status yang masih berjalan. */
    ESP_LOGI(TAG, "stop OK - state STOPPED (terminal di v1.0)");
    return ESP_OK;
}

/* ============================================================
 * Publish publik
 * ============================================================ */

esp_err_t raf_com_publish(const char *topic, const char *data, int qos)
{
    if (s_state != RAF_COM_STATE_RUNNING) {
        return ESP_ERR_INVALID_STATE;
    }
    if (topic == NULL || data == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /* Coba langsung ke MQTT. Jika MQTT belum terhubung/berjalan,
     * jatuh ke offline buffer. */
    if (raf_com_mqtt_publish_now(topic, data, strlen(data), qos) == ESP_OK) {
        return ESP_OK;
    }

    return raf_com_buffer_push(topic, data, qos);
}

/* ============================================================
 * Status
 * ============================================================ */

raf_com_state_t raf_com_get_state(void)
{
    return s_state;
}

raf_com_status_t raf_com_get_status(void)
{
    raf_com_status_t st;
    memset(&st, 0, sizeof(st));

    /* Diambil di luar mutex raf_com: spinlock wifi hanya sebentar dan
     * tidak pernah memanggil balik ke raf_com (tidak ada deadlock). */
    const raf_com_wifi_status_t ws = raf_com_wifi_get_status();
    const raf_com_mqtt_status_t ms = raf_com_mqtt_get_status();

    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }

    st.state = s_state;

    if (s_cfg.device_id != NULL) {
        strncpy(st.device_id, s_cfg.device_id, sizeof(st.device_id) - 1);
    }
    if (s_cfg.fw_version != NULL) {
        strncpy(st.fw_version, s_cfg.fw_version, sizeof(st.fw_version) - 1);
    }

    if (s_init_time_us > 0) {
        st.uptime_s = (uint32_t)((esp_timer_get_time() - s_init_time_us) /
                                 1000000LL);
    }

    st.wifi_connected = ws.connected;
    st.mqtt_connected = ms.connected;
    st.buffer_count   = (uint32_t)raf_com_buffer_count();

    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }

    return st;
}

const raf_com_cfg_t *raf_com_get_config(void)
{
    if (s_state != RAF_COM_STATE_INITIALIZED &&
        s_state != RAF_COM_STATE_RUNNING) {
        return NULL;
    }
    return &s_cfg;
}

esp_err_t raf_com_get_config_copy(raf_com_cfg_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_state != RAF_COM_STATE_INITIALIZED &&
        s_state != RAF_COM_STATE_RUNNING) {
        return ESP_ERR_INVALID_STATE;
    }

    if (s_lock != NULL) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
    memcpy(out, &s_cfg, sizeof(*out));
    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }

    return ESP_OK;
}
