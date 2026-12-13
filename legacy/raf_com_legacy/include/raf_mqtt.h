/*
 * com_mqtt.h
 *
 *  Created on: 14 Sept 2026
 *      Author: Rafdi
 */

 #ifndef RAF_COM_MQTT_H_
 #define RAF_COM_MQTT_H_

 #include "raf_com_types.h"

 esp_err_t raf_com_mqtt_init(void);
 void      raf_com_mqtt_stop(void);
 bool      raf_com_mqtt_is_connected(void);
 uint32_t  raf_com_mqtt_last_tx_ms(void);

 /* Publish arbitrary JSON string */
 esp_err_t raf_com_mqtt_publish(const char *topic, const void *data, size_t len);

 /* Register topic handler — user panggil ini */
 esp_err_t raf_com_mqtt_subscribe(const char *topic,
                                   uint8_t qos,
                                   raf_mqtt_topic_cb_t callback);

 /* User-callable — dipanggil saat network ready */
 esp_err_t raf_com_mqtt_start(void);

 #endif