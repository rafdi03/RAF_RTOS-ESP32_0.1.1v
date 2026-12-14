/*
 * raf_com_config.h
 *
 *  Created on: 30 Sept 2026
 *      Author: Rafdi
 */

 #ifndef RAF_COM_CONFIG_H_
 #define RAF_COM_CONFIG_H_

 /* WiFi defaults (user override) */
 #ifndef RAF_COM_WIFI_SSID
 #define RAF_COM_WIFI_SSID    "CHANGE_ME"
 #endif

 #ifndef RAF_COM_WIFI_PASS
 #define RAF_COM_WIFI_PASS    "CHANGE_ME"
 #endif

 /* Static IP (set to 1 to enable) */
 #ifndef RAF_COM_WIFI_STATIC_IP
 #define RAF_COM_WIFI_STATIC_IP 0
 #endif

 #ifndef RAF_COM_WIFI_IP
 #define RAF_COM_WIFI_IP      "192.168.1.100"
 #endif

 #ifndef RAF_COM_WIFI_GW
 #define RAF_COM_WIFI_GW      "192.168.1.1"
 #endif

 #ifndef RAF_COM_WIFI_NETMASK
 #define RAF_COM_WIFI_NETMASK "255.255.255.0"
 #endif

 #ifndef RAF_COM_WIFI_DNS1
 #define RAF_COM_WIFI_DNS1    "8.8.8.8"
 #endif

 #ifndef RAF_COM_WIFI_DNS2
 #define RAF_COM_WIFI_DNS2    "1.1.1.1"
 #endif

 /* GSM defaults */
 #ifndef RAF_raf_com_gsm_APN
 #define RAF_raf_com_gsm_APN      "internet"
 #endif

 #ifndef RAF_raf_com_gsm_IMEI
 #define RAF_raf_com_gsm_IMEI     ""
 #endif

 /* MQTT defaults */
 #ifndef RAF_COM_MQTT_BROKER
 #define RAF_COM_MQTT_BROKER  "mqtt://broker.emqx.io:1883"
 #endif

 #ifndef RAF_COM_MQTT_CLIENT_ID
 #define RAF_COM_MQTT_CLIENT_ID  "raf-client"
 #endif

 /* Network timeouts */
 #ifndef RAF_COM_WIFI_TIMEOUT_MS
 #define RAF_COM_WIFI_TIMEOUT_MS  30000
 #endif

 #ifndef RAF_raf_com_gsm_TIMEOUT_MS
 #define RAF_raf_com_gsm_TIMEOUT_MS   60000
 #endif

 /* Net manager state machine */
 #ifndef RAF_COM_BOOT_TIMEOUT_MS
 #define RAF_COM_BOOT_TIMEOUT_MS  30000
 #endif

 #ifndef RAF_COM_RUNTIME_DROP_MS
 #define RAF_COM_RUNTIME_DROP_MS  30000
 #endif

 #ifndef RAF_COM_FALLBACK_TIMEOUT_MS
 #define RAF_COM_FALLBACK_TIMEOUT_MS  20000
 #endif

 #ifndef RAF_COM_FALLBACK_MAX_CYCLES
 #define RAF_COM_FALLBACK_MAX_CYCLES  5
 #endif

 #ifndef RAF_COM_TICK_MS
 #define RAF_COM_TICK_MS  1000
 #endif

 /* Reboot guard */
 #ifndef RAF_COM_REBOOT_GUARD_COUNT
 #define RAF_COM_REBOOT_GUARD_COUNT  3
 #endif

 #ifndef RAF_COM_REBOOT_GUARD_WINDOW_S
 #define RAF_COM_REBOOT_GUARD_WINDOW_S  600
 #endif

 /* GSM hardware pins (default untuk TTGO T-Call) */
 #ifndef RAF_raf_com_RAF_COM_GSM_PIN_TX
 #define RAF_raf_com_RAF_COM_GSM_PIN_TX   26
 #endif
 #ifndef RAF_raf_com_gsm_PIN_RX
 #define RAF_raf_com_gsm_PIN_RX   27
 #endif
 #ifndef RAF_raf_com_gsm_PIN_PWR
 #define RAF_raf_com_gsm_PIN_PWR  23
 #endif
 #ifndef RAF_raf_com_gsm_PIN_RST
 #define RAF_raf_com_gsm_PIN_RST  5
 #endif
 #ifndef RAF_raf_com_gsm_PIN_KEY
 #define RAF_raf_com_gsm_PIN_KEY  4
 #endif

 #endif /* RAF_COM_CONFIG_H_ */