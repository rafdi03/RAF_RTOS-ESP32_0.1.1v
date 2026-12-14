/*
 * raf_com_wifi.h
 *
 *  RAF Com - WiFi STA (Fase 2b)
 *
 *  PEMBAGIAN TANGGUNG JAWAB (R1 + R4):
 *    - Modul ini HANYA mengurus driver WiFi: init, start, stop, dan
 *      menerjemahkan event IDF menjadi event bus.
 *    - Event handler di sini TIDAK BOLEH memanggil esp_wifi_connect(),
 *      tidak menghitung retry, tidak melakukan I/O. Tugasnya hanya
 *      raf_com_event_publish() (non-blocking, lihat B1).
 *    - Semua keputusan reconnect (retry, backoff) milik raf_com_netmgr.
 *
 *  Kenapa begini:
 *    Event handler WiFi berjalan di task IDF (prio tinggi). Kalau di
 *    dalamnya ada logika retry atau blocking call, seluruh stack jaringan
 *    ikut tertahan. Dengan hanya publish, handler selesai dalam hitungan
 *    mikrodetik dan netmgr bebas mengatur waktu reconnect.
 *
 *  Alur:
 *    raf_com_init()  -> raf_com_wifi_init()   driver siap, BELUM connect
 *    raf_com_start() -> raf_com_wifi_start()  driver aktif
 *                       WIFI_EVENT_STA_START -> publish RAF_EV_WIFI_STARTED
 *                       GOT_IP               -> publish RAF_EV_WIFI_UP
 *                       STA_DISCONNECTED     -> publish RAF_EV_WIFI_DOWN
 */

#ifndef RAF_COM_WIFI_H_
#define RAF_COM_WIFI_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "raf_com_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool     initialized;             /* driver sudah di-init           */
    bool     started;                 /* esp_wifi_start() sukses        */
    bool     connected;               /* sudah dapat IP (siap dipakai)  */
    int8_t   rssi;                    /* dBm; 0 bila tidak terhubung    */
    uint32_t connect_count;           /* jumlah GOT_IP sejak boot       */
    uint32_t disconnect_count;        /* jumlah STA_DISCONNECTED        */
    int32_t  last_disconnect_reason;  /* wifi_err_reason_t terakhir     */
} raf_com_wifi_status_t;

/**
 * @brief Siapkan NVS, netif, event loop, driver WiFi, dan handler event.
 *
 * Belum melakukan koneksi. Mengembalikan ESP_OK juga bila
 * cfg->wifi.enabled == false (modul sengaja dimatikan).
 *
 * @retval ESP_ERR_INVALID_ARG  cfg NULL / SSID kosong / string terlalu panjang
 * @retval ESP_ERR_INVALID_STATE sudah di-init
 */
esp_err_t raf_com_wifi_init(const raf_com_cfg_t *cfg);

/** @brief esp_wifi_start(). Koneksi pertama dilakukan netmgr. */
esp_err_t raf_com_wifi_start(void);

/** @brief Disconnect + esp_wifi_stop(). Aman dipanggil walau belum start. */
esp_err_t raf_com_wifi_stop(void);

/** @brief Lepas driver + netif. Dipanggil raf_com_stop() setelah bus berhenti. */
esp_err_t raf_com_wifi_deinit(void);

bool raf_com_wifi_is_started(void);

/** @brief Snapshot status (aman dari task mana pun). */
raf_com_wifi_status_t raf_com_wifi_get_status(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_WIFI_H_ */
