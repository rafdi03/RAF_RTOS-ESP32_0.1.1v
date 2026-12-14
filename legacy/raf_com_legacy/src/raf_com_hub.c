/*
 * Com.c
 *
 *  Created on: 7 Sept 2026
 *      Author: Rafdi
 */
 #include "raf_com_hub.h"
 #include "raf_ringbuf.h"

 #include "nvs_flash.h"
 #include "esp_event.h"
 #include "esp_netif.h"
 #include "esp_log.h"
 #include <string.h>

 static const char *TAG = "RAF_COM";

 static raf_tx_handler_t   s_tx[RAF_IF_MAX] = {NULL};
 static raf_cmd_handler_t  s_cmd_handler    = NULL;
 static raf_json_handler_t s_json_handler   = NULL;
 static raf_net_iface_t    s_active         = RAF_NET_NONE;

 /* ============================================================
  * Init
  * ============================================================ */
 esp_err_t raf_com_init(void)
 {
     ESP_LOGI(TAG, "Initializing");

     esp_err_t ret = nvs_flash_init();
     if (ret == ESP_ERR_NVS_NO_FREE_PAGES ||
         ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
         nvs_flash_erase();
         ret = nvs_flash_init();
     }
     if (ret != ESP_OK) {
         ESP_LOGE(TAG, "nvs init failed: %s", esp_err_to_name(ret));
         return ret;
     }

     ESP_ERROR_CHECK(esp_netif_init());
     ESP_ERROR_CHECK(esp_event_loop_create_default());

     return ESP_OK;
 }

 /* ============================================================
  * Handler registration
  * ============================================================ */
 void raf_com_register_tx_handler(raf_if_t iface, raf_tx_handler_t h)
 {
     if (iface < RAF_IF_MAX) s_tx[iface] = h;
 }

 void raf_com_register_cmd_handler(raf_cmd_handler_t h)
 {
     s_cmd_handler = h;
 }

 void raf_com_register_json_handler(raf_json_handler_t h)
 {
     s_json_handler = h;
 }

 /* ============================================================
  * Incoming request
  * ============================================================ */
 bool raf_com_push_request(raf_if_t iface, const void *data, size_t len)
 {
     if (data == NULL || len == 0 || len > sizeof(raf_inbound_req_t)) {
         return false;
     }

     raf_inbound_req_t req;
     memset(&req, 0, sizeof(req));
     memcpy(&req, data, len);
     req.iface_source = (uint8_t)iface;

     return raf_ringbuf_send(&req, sizeof(req), 0);
 }

 /* ============================================================
  * Dispatcher — called from 1ms task
  * ============================================================ */
 static void dispatch_binary(const raf_inbound_req_t *req)
 {
     raf_packet_t resp = {
         .preamble    = RAF_PACKET_PREAMBLE,
         .msg_type    = req->cmd_code | 0x80,
         .payload_len = 0
     };

     if (req->cmd_code == RAF_CMD_PING) {
         const char pong[] = "PONG";
         resp.payload_len = sizeof(pong) - 1;
         memcpy(resp.payload, pong, resp.payload_len);
     } else if (s_cmd_handler) {
         uint8_t out_len = 0;
         if (s_cmd_handler(req->cmd_code, req->payload, req->payload_len,
                           resp.payload, &out_len)) {
             resp.payload_len = (out_len > sizeof(resp.payload))
                              ? sizeof(resp.payload) : out_len;
         } else {
             resp.msg_type = 0xFF;
         }
     } else {
         resp.msg_type = 0xFF;
     }

     resp.crc16 = raf_crc16(&resp, offsetof(raf_packet_t, crc16));

     raf_if_t src = (raf_if_t)req->iface_source;
     if (src < RAF_IF_MAX && s_tx[src]) {
         s_tx[src](&resp, sizeof(resp));
     }
 }

 static void dispatch_json(const char *json_in, size_t len, raf_if_t src)
 {
     char json_out[256] = {0};

     if (s_json_handler && s_json_handler(json_in, json_out, sizeof(json_out))) {
         if (src < RAF_IF_MAX && s_tx[src]) {
             s_tx[src](json_out, strlen(json_out));
         }
     } else {
         const char err[] = "{\"status\":\"ERROR\",\"msg\":\"unknown_req\"}";
         if (src < RAF_IF_MAX && s_tx[src]) {
             s_tx[src](err, strlen(err));
         }
     }
 }

 void raf_com_update_1ms(void)
 {
     size_t item_size = 0;
     raf_inbound_req_t *req = (raf_inbound_req_t *)raf_ringbuf_receive(&item_size, 0);
     if (req == NULL || item_size == 0) return;

     uint8_t first = *(uint8_t *)req;
     raf_if_t src = (raf_if_t)req->iface_source;

     if (first == '{') {
         char json_in[64] = {0};
         size_t n = (item_size < sizeof(json_in) - 1)
                  ? item_size : sizeof(json_in) - 1;
         memcpy(json_in, req, n);
         json_in[n] = '\0';
         dispatch_json(json_in, n, src);
     } else if (first == RAF_PACKET_PREAMBLE) {
         if (raf_verify_crc16(req, offsetof(raf_inbound_req_t, crc16), req->crc16)) {
             dispatch_binary(req);
         } else {
             ESP_LOGW(TAG, "CRC mismatch from IF %u", req->iface_source);
         }
     }

     raf_ringbuf_free(req);
 }

 /* ============================================================
  * Network status query
  * ============================================================ */
 raf_net_iface_t raf_com_get_active_net(void)
 {
     return s_active;
 }

 const char *raf_com_get_active_net_name(void)
 {
     switch (s_active) {
     case RAF_NET_WIFI: return "WiFi";
     case RAF_NET_GSM:  return "GSM";
     default:           return "NONE";
     }
 }

 /* Internal — used by net_manager */
 void raf_com_set_active_net(raf_net_iface_t n) { s_active = n; }