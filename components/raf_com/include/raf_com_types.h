/*
 * raf_com_types.h
 *
 *  RAF Com - Tipe & Konfigurasi Publik
 *
 *  PENTING: file ini TIDAK boleh meng-include app_config.h.
 *  Aplikasi yang mengisi raf_com_cfg_t; framework tetap generic.
 *
 *  ============================================================
 *  KONTRAK STATE (dibaca sebelum menulis modul aplikasi)
 *  ============================================================
 *  UNINITIALIZED -> INITIALIZED -> RUNNING -> STOPPED
 *                       |             |
 *                       +-> ERROR <---+   (hanya kegagalan internal)
 *
 *  - raf_com_init()  : UNINITIALIZED -> INITIALIZED. Config tidak valid
 *                      TIDAK mengubah state (tetap UNINITIALIZED), supaya
 *                      pemanggil bisa memperbaiki config lalu coba lagi.
 *  - raf_com_start() : INITIALIZED -> RUNNING. Menyalakan event bus,
 *                      WiFi driver (Fase 2b), lalu netmgr (Fase 2c).
 *                      Kegagalan start driver TIDAK mengubah state:
 *                      tetap INITIALIZED dan boleh dicoba lagi.
 *  - raf_com_stop()  : RUNNING/INITIALIZED -> STOPPED. Terminal di v1.0;
 *                      init setelah STOPPED mengembalikan INVALID_STATE.
 *
 *  ATURAN WAJIB:
 *  Semua fungsi komunikasi (publish, subscribe, command register, nanti
 *  MQTT publish) WAJIB mengembalikan ESP_ERR_INVALID_STATE bila state
 *  bukan RUNNING. Ini mencegah modul aplikasi "berhasil" memanggil
 *  publish padahal raf_com belum start.
 */

#ifndef RAF_COM_TYPES_H_
#define RAF_COM_TYPES_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================
 * State
 * ============================================================ */
typedef enum {
    RAF_COM_STATE_UNINITIALIZED = 0,
    RAF_COM_STATE_INITIALIZED,     /* config diterima, event bus siap     */
    RAF_COM_STATE_RUNNING,         /* event bus + service berjalan        */
    RAF_COM_STATE_STOPPED,         /* terminal di v1.0                    */
    RAF_COM_STATE_ERROR,           /* kegagalan internal (mutex/queue)    */
} raf_com_state_t;

/* ============================================================
 * Event - dipakai event bus (Fase 2a)
 *
 * RAF_EV_MAX adalah sentinel internal (stop task), bukan event publik.
 * ============================================================ */
typedef enum {
    RAF_EV_WIFI_STARTED = 0,   /* driver STA siap, netmgr boleh connect */
    RAF_EV_WIFI_UP,
    RAF_EV_WIFI_DOWN,
    RAF_EV_NET_UP,
    RAF_EV_NET_DOWN,
    RAF_EV_MQTT_CONNECTED,
    RAF_EV_MQTT_DISCONNECTED,
    RAF_EV_MQTT_PUBLISH_FAILED,
    RAF_EV_BUFFER_FULL,
    RAF_EV_CMD_RECEIVED,
    RAF_EV_HEALTH_WARN,
    RAF_EV_MAX,
} raf_com_event_t;

/* ============================================================
 * Konfigurasi - diisi main.c dari app_config.h
 * ============================================================ */
typedef struct {
    bool        enabled;       /* false = seluruh raf_com dimatikan */
    const char *device_id;
    const char *device_model;
    const char *fw_version;

    struct {
        bool        enabled;       /* false = WiFi dimatikan (mis. uji QEMU) */
        const char *ssid;
        const char *password;      /* boleh "" untuk AP terbuka */
        int         retry_max;     /* peringatan log; perangkat tetap retry */
        int         retry_delay_ms;/* backoff awal, dilipatgandakan s/d 60 s */
    } wifi;

    struct {
        bool        enabled;
        const char *uri;           /* mqtt://host:port  atau mqtts:// */
        const char *user;          /* boleh "" */
        const char *pass;          /* boleh "" */
        int         keepalive_s;
        const char *lwt_topic;
        const char *lwt_online;
        const char *lwt_offline;
    } mqtt;

    struct {
        size_t      buffer_bytes;
        uint32_t    ttl_ms;
        int         cmd_queue_depth;
    } buffer;

    struct {
        bool        enabled;
        const char *topic;      /* topik publish snapshot */
        int         qos;        /* QoS publish */
        uint32_t    period_ms;  /* interval task */
        uint32_t    warn_heap_bytes; /* batas ambang warning heap */
    } health;

    struct {
        bool        enabled;
        int         port_num;
        int         tx_pin;
        int         rx_pin;
        int         baud;
    } uart;

    struct {
        bool        enabled;
        int         tx_pin;
        int         rx_pin;
        uint32_t    bitrate_kbps;
        uint32_t    tx_id;
        uint32_t    rx_id;
    } can;
} raf_com_cfg_t;

/* ============================================================
 * Status snapshot - untuk troubleshoot & HTTP /status
 *
 * STABILITY: EXTENDED (v1.x). Field baru hanya boleh ditambah di akhir;
 * jangan akses field lewat offset/index mentah.
 * ============================================================ */
typedef struct {
    raf_com_state_t state;
    char            device_id[32];
    char            fw_version[16];

    uint32_t        uptime_s;
    bool            wifi_connected;
    bool            mqtt_connected;

    uint32_t        buffer_count;
    uint32_t        last_error;
    uint64_t        last_error_ts;
} raf_com_status_t;

/* ============================================================
 * Lifecycle
 * ============================================================ */

/**
 * @brief Validasi + simpan konfigurasi, siapkan event bus (queue).
 *
 * STABILITY: STABLE (v1.x).
 *
 * Idempotent-safe: panggilan kedua mengembalikan ESP_ERR_INVALID_STATE.
 * Config tidak valid -> ESP_ERR_INVALID_ARG dan state TETAP UNINITIALIZED.
 * String di dalam cfg hanya disalin pointer-nya, jadi harus tetap valid
 * selama aplikasi berjalan (string literal dari app_config.h aman).
 */
esp_err_t raf_com_init(const raf_com_cfg_t *cfg);

/**
 * @brief INITIALIZED -> RUNNING (nyalakan event bus + service).
 *
 * STABILITY: STABLE (v1.x).
 */
esp_err_t raf_com_start(void);

/**
 * @brief RUNNING/INITIALIZED -> STOPPED.
 *
 * STABILITY: STABLE (v1.x).
 *
 * Sengaja INDEPENDEN dari raf_stop() di raf_core: tidak ada saling
 * ketergantungan lifecycle. STOPPED bersifat terminal di v1.0.
 */
esp_err_t raf_com_stop(void);

/** @brief State saat ini (aman dari task mana pun). STABILITY: STABLE (v1.x). */
raf_com_state_t raf_com_get_state(void);

/** @brief Snapshot status (aman dipanggil kapan saja). STABILITY: EXTENDED (v1.x). */
raf_com_status_t raf_com_get_status(void);

/**
 * @brief Konfigurasi aktif - HANYA BACA.
 *
 * Return NULL bila belum init / error. Jangan simpan pointer ini untuk
 * ditulis; gunakan raf_com_get_config_copy() bila butuh salinan.
 */
const raf_com_cfg_t *raf_com_get_config(void);

/**
 * @brief Salin konfigurasi aktif ke *out.
 *
 * @retval ESP_OK              salinan valid
 * @retval ESP_ERR_INVALID_ARG out == NULL
 * @retval ESP_ERR_INVALID_STATE belum init / error / stopped
 */
esp_err_t raf_com_get_config_copy(raf_com_cfg_t *out);

#ifdef __cplusplus
}
#endif

#endif /* RAF_COM_TYPES_H_ */
