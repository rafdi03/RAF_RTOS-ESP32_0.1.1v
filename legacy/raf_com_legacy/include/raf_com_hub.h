/*
 * raf_com_hub.h
 *
 *  Created on: 30 Sept 2026
 *      Author: Rafdi
 */


 #ifndef RAF_COM_HUB_H_
 #define RAF_COM_HUB_H_

 #include "raf_com_types.h"

 #ifdef __cplusplus
 extern "C" {
 #endif

 /* Lifecycle */
 esp_err_t raf_com_init(void);
 void      raf_com_update_1ms(void);

 /* Handler registration */
 void raf_com_register_tx_handler(raf_if_t iface, raf_tx_handler_t handler);
 void raf_com_register_cmd_handler(raf_cmd_handler_t handler);
 void raf_com_register_json_handler(raf_json_handler_t handler);

 /* Push incoming request (thread-safe / ISR-safe available) */
 bool raf_com_push_request(raf_if_t iface, const void *data, size_t len);

 /* Active network query */
 raf_net_iface_t raf_com_get_active_net(void);
 const char     *raf_com_get_active_net_name(void);

 #ifdef __cplusplus
 }
 #endif

 #endif /* RAF_COM_HUB_H_ */
