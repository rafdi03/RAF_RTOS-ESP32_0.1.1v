/*
 * raf_com_types.h
 *
 *  Created on: 30 Sept 2026
 *      Author: Rafdi
 */

#ifndef COMPONENTS_RAF_COM_INCLUDE_RAF_COM_TYPES_H_
#define COMPONENTS_RAF_COM_INCLUDE_RAF_COM_TYPES_H_


#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 8 universal communication interfaces */
typedef enum {
    RAF_IF_UART = 0,
    RAF_IF_MODBUS,
    RAF_IF_LORA,
    RAF_IF_WIFI_HTTP,
    RAF_IF_MQTT,
    RAF_IF_CAN,
    RAF_IF_BLE,
    RAF_IF_ESPNOW,
    RAF_IF_MAX
} raf_if_t;

/* Standard command codes */
typedef enum {
    RAF_CMD_PING          = 0x01,
    RAF_CMD_ALL_SENSORS   = 0x02,
    RAF_CMD_SYS_STATUS    = 0x05,
    RAF_CMD_CUSTOM        = 0x0F,
} raf_cmd_t;

/* Inbound request packet (binary) */
typedef struct {
    uint8_t  preamble;
    uint8_t  cmd_code;
    uint8_t  payload_len;
    uint8_t  payload[32];
    uint16_t crc16;
    uint8_t  iface_source;
} __attribute__((packed)) raf_inbound_req_t;

/* Network interface active */
typedef enum {
    RAF_NET_NONE = 0,
    RAF_NET_WIFI,
    RAF_NET_GSM,
} raf_net_iface_t;

/* ============================================================
 * Callbacks
 * ============================================================ */

typedef esp_err_t (*raf_tx_handler_t)(const void *data, size_t len);

typedef bool (*raf_cmd_handler_t)(uint8_t cmd_code,
                                   const uint8_t *in_payload, uint8_t in_len,
                                   uint8_t *out_payload, uint8_t *out_len);

typedef bool (*raf_json_handler_t)(const char *json_req,
                                    char *json_resp, size_t max_resp_len);

/* MQTT topic handler — user provides this to handle specific topics */
typedef void (*raf_mqtt_topic_cb_t)(const char *topic,
                                     const char *data, size_t len);

#ifdef __cplusplus
}
#endif


#endif /* COMPONENTS_RAF_COM_INCLUDE_RAF_COM_TYPES_H_ */
