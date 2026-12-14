/*
 * com_wifi.h
 *
 *  Created on: 14 Sept 2026
 *      Author: Rafdi
 *
 *  Deskripsi: Modul komunikasi WiFi Station (STA Mode) dan event loop.
 */

#ifndef MAIN_COMMUNICATION_COM_WIFI_H_
#define MAIN_COMMUNICATION_COM_WIFI_H_

#include "esp_err.h"
#include <stdbool.h>

esp_err_t raf_raf_com_wifi_init(const char *ssid, const char *pass);
esp_err_t raf_com_wifi_start(void);        /* pakai config default */
void      raf_com_wifi_stop(void);
bool      raf_com_wifi_is_connected(void);
bool      raf_com_wifi_wait_connected(uint32_t timeout_ms);
void      raf_com_wifi_notify_change(bool connected); /* internal */
#endif /* MAIN_COMMUNICATION_COM_WIFI_H_ */
