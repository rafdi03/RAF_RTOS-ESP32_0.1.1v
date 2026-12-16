/*
 * raf_com.h
 *
 *  RAF Com - Umbrella Header
 *
 *  Aplikasi cukup meng-include file ini. Header lain ditambahkan
 *  bertahap sesuai fase (wifi, netmgr, mqtt, cmd, health, http).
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
 * @brief Publish ke MQTT; kalau MQTT belum terhubung, item masuk offline buffer.
 *
 * STABILITY: STABLE (v1.x). Perubahan breaking hanya di v2.0.
 *
 * @retval ESP_OK                publish dikirim atau ditampung offline buffer
 * @retval ESP_ERR_INVALID_ARG   topic atau data NULL
 * @retval ESP_ERR_INVALID_STATE raf_com belum RUNNING
 * @retval ESP_ERR_INVALID_SIZE  topic >= 64 atau data >= 192 byte (saat offline)
 * @retval ESP_ERR_NO_MEM        buffer penuh dan item gagal masuk
 *
 * @note Non-blocking. Jika buffer penuh, item tertua dibuang (FIFO).
 */
esp_err_t raf_com_publish(const char *topic, const char *data, int qos);

#endif /* RAF_COM_H_ */
