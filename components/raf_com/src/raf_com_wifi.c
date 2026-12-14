/*
 * raf_com_wifi.c
 *
 *  RAF Com - WiFi STA (Fase 2b)
 *
 *  Aturan yang dipegang di file ini:
 *    R1  event handler hanya publish, tidak blocking, tidak I/O berat
 *    R4  reconnect BUKAN tugas file ini (itu netmgr)
 *    R8  fail-fast saat init: SSID/password divalidasi sebelum driver
 *        disentuh, supaya kesalahan config terlihat di log awal
 *
 *  Tidak ada satu pun pemanggilan esp_wifi_connect() di sini. Kalau nanti
 *  ada yang menambahkannya, aturan pembagian tugas rusak: netmgr akan
 *  bertabrakan dengan handler dan jumlah retry tidak lagi terkendali.
 */

#include "raf_com_wifi.h"

#include <string.h>

#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_ip_addr.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "nvs_flash.h"

#include "raf_com_event.h"

static const char *TAG = "RAF_WIFI";

/* Batas driver WiFi (bukan batas kita): SSID 32 byte, password 64 byte. */
#define RAF_WIFI_SSID_MAX 32
#define RAF_WIFI_PASS_MAX 64

static bool                 s_initialized = false;
static volatile bool        s_started     = false;
static esp_netif_t         *s_netif       = NULL;
static esp_event_handler_instance_t s_h_wifi = NULL;
static esp_event_handler_instance_t s_h_ip   = NULL;

/* Status ditulis dari task event IDF dan dibaca task lain. */
static portMUX_TYPE          s_mux = portMUX_INITIALIZER_UNLOCKED;
static raf_com_wifi_status_t s_status;

/* ============================================================
 * Event handler - HANYA publish (B1 / R1)
 * ============================================================ */
static void wifi_event_handler(void *arg,
                               esp_event_base_t base,
                               int32_t id,
                               void *data)
{
    (void)arg;

    if (base == WIFI_EVENT) {
        switch (id) {
        case WIFI_EVENT_STA_START:
            portENTER_CRITICAL(&s_mux);
            s_status.started = true;
            portEXIT_CRITICAL(&s_mux);

            ESP_LOGI(TAG, "driver STA siap; connect diatur netmgr");
            (void)raf_com_event_publish(RAF_EV_WIFI_STARTED, 0);
            break;

        case WIFI_EVENT_STA_CONNECTED:
            ESP_LOGI(TAG, "terhubung ke AP, menunggu DHCP");
            break;

        case WIFI_EVENT_STA_DISCONNECTED: {
            const wifi_event_sta_disconnected_t *d =
                (const wifi_event_sta_disconnected_t *)data;
            const uint32_t reason = (d != NULL) ? (uint32_t)d->reason : 0;

            portENTER_CRITICAL(&s_mux);
            s_status.connected              = false;
            s_status.rssi                   = 0;
            s_status.last_disconnect_reason = (int32_t)reason;
            s_status.disconnect_count++;
            portEXIT_CRITICAL(&s_mux);

            ESP_LOGW(TAG, "disconnect, reason=%lu",
                     (unsigned long)reason);
            (void)raf_com_event_publish(RAF_EV_WIFI_DOWN, reason);
            break;
        }

        default:
            break;
        }
        return;
    }

    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *ev = (const ip_event_got_ip_t *)data;
        wifi_ap_record_t ap;
        int8_t rssi = 0;

        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            rssi = (int8_t)ap.rssi;
        }

        portENTER_CRITICAL(&s_mux);
        s_status.connected = true;
        s_status.rssi      = rssi;
        s_status.connect_count++;
        portEXIT_CRITICAL(&s_mux);

        ESP_LOGI(TAG, "got IP " IPSTR ", rssi=%d dBm",
                 IP2STR(&ev->ip_info.ip), (int)rssi);
        (void)raf_com_event_publish(RAF_EV_WIFI_UP, 0);
    }
}

/* ============================================================
 * Lifecycle
 * ============================================================ */
esp_err_t raf_com_wifi_init(const raf_com_cfg_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!cfg->wifi.enabled) {
        ESP_LOGI(TAG, "WiFi dimatikan lewat config (wifi.enabled=false)");
        return ESP_OK;
    }
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (cfg->wifi.ssid == NULL || cfg->wifi.password == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    const size_t ssid_len = strlen(cfg->wifi.ssid);
    const size_t pass_len = strlen(cfg->wifi.password);

    if (ssid_len == 0 || ssid_len >= RAF_WIFI_SSID_MAX) {
        ESP_LOGE(TAG, "panjang SSID tidak valid (%u byte)",
                 (unsigned)ssid_len);
        return ESP_ERR_INVALID_ARG;
    }
    if (pass_len >= RAF_WIFI_PASS_MAX) {
        ESP_LOGE(TAG, "panjang password tidak valid (%u byte)",
                 (unsigned)pass_len);
        return ESP_ERR_INVALID_ARG;
    }

    /* NVS dipakai driver WiFi/PHY. Kalau partisi rusak, resep IDF:
     * erase sekali lalu init lagi. */
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
        err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS perlu di-erase (%s)", esp_err_to_name(err));
        ESP_RETURN_ON_ERROR(nvs_flash_erase(), TAG, "nvs_flash_erase");
        err = nvs_flash_init();
    }
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "nvs_flash_init: %s", esp_err_to_name(err));
        return err;
    }

    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "esp_netif_init");

    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "esp_event_loop_create_default: %s",
                 esp_err_to_name(err));
        return err;
    }

    s_netif = esp_netif_create_default_wifi_sta();
    if (s_netif == NULL) {
        ESP_LOGE(TAG, "gagal membuat netif STA");
        return ESP_FAIL;
    }

    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init_cfg), TAG, "esp_wifi_init");

    /* Simpan config di RAM: koneksi tidak menulis NVS setiap retry.
     * Ini penting untuk umur flash dan untuk soak test reconnect. */
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM),
                        TAG, "esp_wifi_set_storage");

    ESP_RETURN_ON_ERROR(
        esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                            &wifi_event_handler, NULL,
                                            &s_h_wifi),
        TAG, "register WIFI_EVENT");
    ESP_RETURN_ON_ERROR(
        esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                            &wifi_event_handler, NULL,
                                            &s_h_ip),
        TAG, "register IP_EVENT");

    wifi_config_t wcfg;
    memset(&wcfg, 0, sizeof(wcfg));
    memcpy(wcfg.sta.ssid, cfg->wifi.ssid, ssid_len);
    memcpy(wcfg.sta.password, cfg->wifi.password, pass_len);
    wcfg.sta.threshold.authmode = (pass_len == 0) ? WIFI_AUTH_OPEN
                                                  : WIFI_AUTH_WPA2_PSK;
    wcfg.sta.sae_pwe_h2e        = WPA3_SAE_PWE_BOTH;

    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "set mode STA");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &wcfg),
                        TAG, "set config STA");

    memset(&s_status, 0, sizeof(s_status));
    s_initialized = true;

    ESP_LOGI(TAG, "init OK - SSID '%s' (%s)",
             cfg->wifi.ssid,
             (pass_len == 0) ? "tanpa password" : "dengan password");
    return ESP_OK;
}

esp_err_t raf_com_wifi_start(void)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_started) {
        return ESP_ERR_INVALID_STATE;
    }

    const esp_err_t err = esp_wifi_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_start: %s", esp_err_to_name(err));
        return err;
    }

    s_started = true;
    ESP_LOGI(TAG, "start: driver WiFi aktif");
    return ESP_OK;
}

esp_err_t raf_com_wifi_stop(void)
{
    if (!s_started) {
        return ESP_OK;
    }

    (void)esp_wifi_disconnect();

    const esp_err_t err = esp_wifi_stop();

    s_started = false;
    portENTER_CRITICAL(&s_mux);
    s_status.started   = false;
    s_status.connected = false;
    s_status.rssi      = 0;
    portEXIT_CRITICAL(&s_mux);

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_wifi_stop: %s", esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "stop");
    return ESP_OK;
}

esp_err_t raf_com_wifi_deinit(void)
{
    if (!s_initialized) {
        return ESP_OK;
    }

    (void)raf_com_wifi_stop();

    if (s_h_wifi != NULL) {
        (void)esp_event_handler_instance_unregister(WIFI_EVENT,
                                                    ESP_EVENT_ANY_ID,
                                                    s_h_wifi);
        s_h_wifi = NULL;
    }
    if (s_h_ip != NULL) {
        (void)esp_event_handler_instance_unregister(IP_EVENT,
                                                    IP_EVENT_STA_GOT_IP,
                                                    s_h_ip);
        s_h_ip = NULL;
    }

    const esp_err_t err = esp_wifi_deinit();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_wifi_deinit: %s", esp_err_to_name(err));
    }

    if (s_netif != NULL) {
        esp_netif_destroy_default_wifi(s_netif);
        s_netif = NULL;
    }

    s_initialized = false;
    memset(&s_status, 0, sizeof(s_status));

    ESP_LOGI(TAG, "deinit");
    return ESP_OK;
}

bool raf_com_wifi_is_started(void)
{
    return s_started;
}

raf_com_wifi_status_t raf_com_wifi_get_status(void)
{
    raf_com_wifi_status_t out;

    portENTER_CRITICAL(&s_mux);
    out = s_status;
    portEXIT_CRITICAL(&s_mux);

    return out;
}
