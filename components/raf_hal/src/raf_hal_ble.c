/*
 * raf_hal_ble.c
 *
 *  RAF HAL - ESP32 NimBLE GATT Nordic UART Service (NUS) Implementation
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#include "raf_hal_ble.h"

#include <string.h>

#include "esp_log.h"
#include "sdkconfig.h"

static const char *TAG = "RAF_HAL_BLE";

#if CONFIG_BT_ENABLED && CONFIG_BT_NIMBLE_ENABLED

#include "host/ble_hs.h"
#include "host/ble_uuid.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "nvs_flash.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#define BLE_RX_TMP_MAX 192U

static bool                s_initialized = false;
static volatile bool       s_connected = false;
static volatile bool       s_notify_enabled = false;
static uint16_t            s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t            s_tx_val_handle = 0;
static uint16_t            s_mtu = 23U;
static uint8_t             s_own_addr_type = 0;
static raf_hal_ble_rx_cb_t s_rx_cb = NULL;
static void               *s_rx_ctx = NULL;
static char                s_dev_name[32] = "RAF-ESP32";

/* NUS Service: 6E400001-B5A3-F393-E0A9-E50E24DCCA9E */
static const ble_uuid128_t s_nus_svc_uuid =
    BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
                     0x93, 0xf3, 0xa3, 0xb5, 0x01, 0x00, 0x40, 0x6e);

/* NUS RX Write: 6E400002-B5A3-F393-E0A9-E50E24DCCA9E */
static const ble_uuid128_t s_nus_rx_uuid =
    BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
                     0x93, 0xf3, 0xa3, 0xb5, 0x02, 0x00, 0x40, 0x6e);

/* NUS TX Notify: 6E400003-B5A3-F393-E0A9-E50E24DCCA9E */
static const ble_uuid128_t s_nus_tx_uuid =
    BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
                     0x93, 0xf3, 0xa3, 0xb5, 0x03, 0x00, 0x40, 0x6e);

static void ble_start_advertising(void);

static int gatt_nus_access(uint16_t conn_handle, uint16_t attr_handle,
                           struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)attr_handle;
    (void)arg;

    if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        const uint16_t total = OS_MBUF_PKTLEN(ctxt->om);
        if (total == 0U) {
            return 0;
        }
        uint8_t buf[BLE_RX_TMP_MAX];
        const uint16_t to_copy = (total < sizeof(buf)) ? total : (uint16_t)sizeof(buf);
        uint16_t copied = 0;
        int rc = ble_hs_mbuf_to_flat(ctxt->om, buf, to_copy, &copied);
        if (rc == 0 && copied > 0U && s_rx_cb != NULL) {
            s_rx_cb(buf, (size_t)copied, s_rx_ctx);
        }
        return 0;
    }

    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        const char *ready = "RAF-BLE";
        int rc = os_mbuf_append(ctxt->om, ready, strlen(ready));
        return (rc == 0) ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }

    return BLE_ATT_ERR_UNLIKELY;
}

static const struct ble_gatt_svc_def s_gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_nus_svc_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid      = &s_nus_rx_uuid.u,
                .access_cb = gatt_nus_access,
                .flags     = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
            },
            {
                .uuid       = &s_nus_tx_uuid.u,
                .access_cb  = gatt_nus_access,
                .val_handle = &s_tx_val_handle,
                .flags      = BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ,
            },
            { 0 }
        },
    },
    { 0 }
};

static int ble_gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;

    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            s_conn_handle = event->connect.conn_handle;
            s_connected = true;
            s_mtu = 23U;
            ESP_LOGI(TAG, "BLE client connected (handle=%u)",
                     (unsigned)s_conn_handle);
        } else {
            s_connected = false;
            s_notify_enabled = false;
            ble_start_advertising();
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "BLE client disconnected (reason=%d)",
                 event->disconnect.reason);
        s_connected = false;
        s_notify_enabled = false;
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        s_mtu = 23U;
        ble_start_advertising();
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        ble_start_advertising();
        return 0;

    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == s_tx_val_handle) {
            s_notify_enabled = (event->subscribe.cur_notify != 0);
            ESP_LOGI(TAG, "BLE notify %s",
                     s_notify_enabled ? "ENABLED" : "DISABLED");
        }
        return 0;

    case BLE_GAP_EVENT_MTU:
        s_mtu = event->mtu.value;
        ESP_LOGI(TAG, "BLE MTU updated -> %u", (unsigned)s_mtu);
        return 0;

    default:
        return 0;
    }
}

static void ble_start_advertising(void)
{
    struct ble_hs_adv_fields fields;
    memset(&fields, 0, sizeof(fields));

    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = (uint8_t *)s_dev_name;
    fields.name_len = (uint8_t)strlen(s_dev_name);
    fields.name_is_complete = 1;

    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGW(TAG, "adv_set_fields failed rc=%d", rc);
        return;
    }

    struct ble_hs_adv_fields rsp;
    memset(&rsp, 0, sizeof(rsp));
    rsp.uuids128 = (ble_uuid128_t *)&s_nus_svc_uuid;
    rsp.num_uuids128 = 1;
    rsp.uuids128_is_complete = 1;
    (void)ble_gap_adv_rsp_set_fields(&rsp);

    struct ble_gap_adv_params adv_params;
    memset(&adv_params, 0, sizeof(adv_params));
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;

    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER,
                           &adv_params, ble_gap_event, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGW(TAG, "adv_start failed rc=%d", rc);
    }
}

static void on_ble_sync(void)
{
    int rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_hs_id_infer_auto failed rc=%d", rc);
        return;
    }
    ble_start_advertising();
}

static void on_ble_reset(int reason)
{
    ESP_LOGW(TAG, "NimBLE reset reason=%d", reason);
}

static void ble_host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

esp_err_t raf_hal_ble_init(const char *device_name,
                           raf_hal_ble_rx_cb_t rx_cb,
                           void *ctx)
{
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    if (device_name != NULL && device_name[0] != '\0') {
        strncpy(s_dev_name, device_name, sizeof(s_dev_name) - 1);
        s_dev_name[sizeof(s_dev_name) - 1] = '\0';
    }
    s_rx_cb = rx_cb;
    s_rx_ctx = ctx;

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
        err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        (void)nvs_flash_erase();
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_flash_init failed: %s", esp_err_to_name(err));
        return err;
    }

    err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init failed: %s", esp_err_to_name(err));
        return err;
    }

    ble_hs_cfg.reset_cb = on_ble_reset;
    ble_hs_cfg.sync_cb  = on_ble_sync;

    ble_svc_gap_init();
    ble_svc_gatt_init();
    (void)ble_svc_gap_device_name_set(s_dev_name);

    int rc = ble_gatts_count_cfg(s_gatt_svcs);
    if (rc == 0) {
        rc = ble_gatts_add_svcs(s_gatt_svcs);
    }
    if (rc != 0) {
        ESP_LOGE(TAG, "GATT NUS registration failed rc=%d", rc);
        (void)nimble_port_deinit();
        return ESP_FAIL;
    }

    nimble_port_freertos_init(ble_host_task);
    s_initialized = true;
    ESP_LOGI(TAG, "BLE NimBLE init OK (name=%s)", s_dev_name);
    return ESP_OK;
}

esp_err_t raf_hal_ble_deinit(void)
{
    if (!s_initialized) {
        return ESP_OK;
    }
    (void)nimble_port_stop();
    (void)nimble_port_deinit();
    s_connected = false;
    s_notify_enabled = false;
    s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_initialized = false;
    return ESP_OK;
}

esp_err_t raf_hal_ble_notify(const uint8_t *data, size_t len)
{
    if (!s_initialized || !s_connected || !s_notify_enabled ||
        s_conn_handle == BLE_HS_CONN_HANDLE_NONE) {
        return ESP_ERR_INVALID_STATE;
    }
    if (data == NULL || len == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    size_t chunk_max = (s_mtu > 3U) ? (size_t)(s_mtu - 3U) : 20U;
    if (chunk_max > 180U) {
        chunk_max = 180U;
    }

    size_t offset = 0U;
    while (offset < len) {
        const size_t chunk = ((len - offset) > chunk_max)
                                 ? chunk_max : (len - offset);
        struct os_mbuf *om = ble_hs_mbuf_from_flat(data + offset, chunk);
        if (om == NULL) {
            return ESP_ERR_NO_MEM;
        }
        int rc = ble_gatts_notify_custom(s_conn_handle, s_tx_val_handle, om);
        if (rc != 0) {
            return ESP_FAIL;
        }
        offset += chunk;
    }
    return ESP_OK;
}

bool raf_hal_ble_is_connected(void)
{
    return s_connected;
}

bool raf_hal_ble_is_notify_enabled(void)
{
    return s_connected && s_notify_enabled;
}

#else

esp_err_t raf_hal_ble_init(const char *device_name,
                           raf_hal_ble_rx_cb_t rx_cb,
                           void *ctx)
{
    (void)device_name;
    (void)rx_cb;
    (void)ctx;
    ESP_LOGW(TAG, "BT/NimBLE disabled in sdkconfig");
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t raf_hal_ble_deinit(void)
{
    return ESP_OK;
}

esp_err_t raf_hal_ble_notify(const uint8_t *data, size_t len)
{
    (void)data;
    (void)len;
    return ESP_ERR_NOT_SUPPORTED;
}

bool raf_hal_ble_is_connected(void)
{
    return false;
}

bool raf_hal_ble_is_notify_enabled(void)
{
    return false;
}

#endif
