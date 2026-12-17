/*
 * raf_services.h
 *
 *  RAF App - Opt-In Service Facade (Tinggal Uncomment atau Hapus)
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 *
 *  Memungkinkan user memilih layanan secara modular dari main/user_app.c:
 *    - raf_service_wired_enable(...)     -> UART / CAN Bus (C01/C02)
 *    - raf_service_wifi_mqtt_enable(...) -> WiFi STA + MQTT + Health
 *    - raf_service_logger_enable(...)    -> Data Logger (Flash / SD Card)
 *    - raf_service_ble_enable(...)       -> Bluetooth BLE (NimBLE NUS)
 *    - raf_service_ota_enable(...)       -> OTA Firmware Update + Rollback
 *  Layanan yang di-comment atau dihapus tidak memakan task/RAM dan tidak
 *  menyebabkan error kompilasi maupun kegagalan boot.
 */

#ifndef RAF_SERVICES_H_
#define RAF_SERVICES_H_

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

#include "raf_ble.h"
#include "raf_com.h"
#include "raf_logger.h"
#include "raf_ota.h"

#ifdef __cplusplus
extern "C" {
#endif

struct raf_module_s;

void      raf_services_reset(void);
esp_err_t raf_service_wired_enable(const raf_com_cfg_t *cfg,
                                   raf_com_link_rx_cb_t rx_cb,
                                   void *ctx);
esp_err_t raf_service_wifi_mqtt_enable(const raf_com_cfg_t *cfg);
esp_err_t raf_service_logger_enable(const raf_logger_cfg_t *cfg);
esp_err_t raf_service_ble_enable(const raf_ble_cfg_t *cfg,
                                 raf_ble_rx_cb_t rx_cb,
                                 void *ctx);
esp_err_t raf_service_ota_enable(const raf_ota_cfg_t *cfg);

esp_err_t raf_services_boot(const struct raf_module_s *modules,
                            size_t module_count);

bool raf_service_is_wired_enabled(void);
bool raf_service_is_wifi_mqtt_enabled(void);
bool raf_service_is_logger_enabled(void);
bool raf_service_is_ble_enabled(void);
bool raf_service_is_ota_enabled(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_SERVICES_H_ */
