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

/* @brief Publish ke MQTT; kalau MQTT belum terhubung, item
 * masuk offline buffer. Non-blocking. */
esp_err_t raf_com_publish(const char *topic, const char *data, int qos);

#endif /* RAF_COM_H_ */
