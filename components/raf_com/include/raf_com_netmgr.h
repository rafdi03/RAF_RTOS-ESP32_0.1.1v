/*
 * raf_com_netmgr.h
 *
 *  RAF Com - Network Manager (Fase 2c)
 *
 *  PEMILIK TUNGGAL state koneksi (R4). Hanya netmgr yang boleh:
 *    - memanggil esp_wifi_connect()
 *    - menghitung retry dan backoff
 *    - menentukan kapan perangkat dianggap online
 *
 *  Modul lain (MQTT, health, LCD) hanya membaca lewat
 *  raf_com_netmgr_is_online() atau raf_com_netmgr_get_status(), dan
 *  bereaksi pada event RAF_EV_NET_UP / RAF_EV_NET_DOWN.
 *
 *  State machine:
 *
 *      IDLE --(WIFI_STARTED)--> CONNECTING --(WIFI_UP)--> ONLINE
 *                                   |                       |
 *                                   | timeout 15 s          | WIFI_DOWN
 *                                   v                       v
 *                                BACKOFF <------------------+
 *                                   |
 *                                   | backoff habis
 *                                   +--> CONNECTING
 *
 *  Backoff: retry_delay_ms (config) x 2 setiap kegagalan, maksimum 60 s.
 *  retry_max hanya untuk peringatan log; perangkat TETAP mencoba, supaya
 *  pulih sendiri setelah router mati lama (skenario soak test).
 */

#ifndef RAF_COM_NETMGR_H_
#define RAF_COM_NETMGR_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "raf_com_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    RAF_NET_IDLE = 0,
    RAF_NET_CONNECTING,
    RAF_NET_ONLINE,
    RAF_NET_BACKOFF,
} raf_com_net_state_t;

/**
 * @brief Snapshot status koneksi internal netmgr.
 *
 * STABILITY: INTERNAL. Struktur detail dapat berubah; aplikasi sebaiknya
 * memakai raf_com_netmgr_is_online() atau raf_com_get_status().
 */
typedef struct {
    raf_com_net_state_t state;
    uint32_t            state_since_ms;
    uint32_t            retry_count;   /* attempt sejak ONLINE terakhir */
    uint32_t            backoff_ms;    /* backoff berlaku saat ini      */
    int32_t             last_reason;   /* reason WIFI_DOWN terakhir     */
    bool                online;
} raf_com_netmgr_status_t;

/**
 * @brief Siapkan event group + subscribe event bus. TANPA task.
 *
 * Dipanggil raf_com_init() karena subscribe hanya boleh sebelum bus
 * berjalan. Bila WiFi dimatikan di config, fungsi ini no-op.
 */
esp_err_t raf_com_netmgr_init(const raf_com_cfg_t *cfg);

/** @brief Buat task state machine. Dipanggil raf_com_start(). */
esp_err_t raf_com_netmgr_start(void);

/** @brief Hentikan task (maks 1 detik). Aman dipanggil walau belum start. */
esp_err_t raf_com_netmgr_stop(void);

/** @brief Hapus event group. Dipanggil setelah event bus berhenti. */
esp_err_t raf_com_netmgr_deinit(void);

/** @brief True bila sudah dapat IP dan belum terputus. */
bool raf_com_netmgr_is_online(void);

/** @brief Snapshot status (aman dari task mana pun). */
raf_com_netmgr_status_t raf_com_netmgr_get_status(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_NETMGR_H_ */
