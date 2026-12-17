/*
 * raf_com.h
 *
 *  RAF Com - Umbrella Header
 *
 *  Applications only need to include this file. Other headers are added
 *  incrementally by phase (wifi, netmgr, mqtt, cmd, health, http).
 */

#ifndef RAF_COM_H_
#define RAF_COM_H_

#include "raf_com_types.h"
#include "raf_com_event.h"
#include "raf_com_wifi.h"
#include "raf_com_netmgr.h"
#include "raf_com_buffer.h"
#include "raf_com_cmd.h"
#include "raf_com_mqtt.h"
#include "raf_com_health.h"
#include "raf_com_uart.h"
#include "raf_com_can.h"
#include "raf_com_link.h"

/**
 * @brief Publish to MQTT; if MQTT is not connected, enqueue into offline buffer.
 *
 * STABILITY: STABLE (v1.x). Breaking changes only in v2.0.
 *
 * @retval ESP_OK                published or queued into offline buffer
 * @retval ESP_ERR_INVALID_ARG   topic or data is NULL
 * @retval ESP_ERR_INVALID_STATE raf_com is not RUNNING
 * @retval ESP_ERR_INVALID_SIZE  topic >= 64 or data >= 192 bytes (when offline)
 * @retval ESP_ERR_NO_MEM        buffer full and item failed to enqueue
 *
 * @note Non-blocking. If the buffer is full, the oldest item is dropped (FIFO).
 */
esp_err_t raf_com_publish(const char *topic, const char *data, int qos);

#endif /* RAF_COM_H_ */
