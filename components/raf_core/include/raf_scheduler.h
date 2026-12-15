/*
 * raf_scheduler.h
 *
 *  RAF Core - Task Scheduler API
 *  Created on: 4 Sept 2026
 *      Author: Rafdi
 *
 *  Copyright (c) 2026 RAF Framework
 *  Licensed under Apache-2.0
 */

#ifndef RAF_CORE_RAF_SCHEDULER_H_
#define RAF_CORE_RAF_SCHEDULER_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <inttypes.h>
#include <string.h>

#include "esp_err.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "raf_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================
 * Task Configuration Limits
 * ============================================================ */
#define RAF_TASK_MAX              RAF_CONFIG_MAX_TASKS
#define RAF_TASK_NAME_MAX_LEN     RAF_CONFIG_TASK_NAME_MAX_LEN
#define RAF_TASK_INVALID_ID       0xFFFF

/* ============================================================
 * Types
 * ============================================================ */

typedef uint16_t raf_task_id_t;

/**
 * @brief State scheduler.
 *
 * Lifecycle normal:
 *   UNINITIALIZED -> INITIALIZED -> REGISTERING -> RUNNING
 *   RUNNING -> (raf_stop) -> STOPPED -> (raf_init) -> INITIALIZED ...
 *
 * ERROR = kondisi fatal (mutex/WDT/task gagal dibuat). Tidak bisa
 * dilanjutkan tanpa reset, kecuali dengan raf_stop() saat masih RUNNING.
 */
typedef enum {
    RAF_STATE_UNINITIALIZED = 0,
    RAF_STATE_INITIALIZED,
    RAF_STATE_REGISTERING,
    RAF_STATE_RUNNING,
    RAF_STATE_STOPPED,
    RAF_STATE_ERROR,
} raf_scheduler_state_t;

typedef enum {
    RAF_PRIO_BACKGROUND = 1,   /* Idle-ish tasks        */
    RAF_PRIO_LOW        = 2,   /* Slow poll             */
    RAF_PRIO_MID        = 3,   /* Regular sensors       */
    RAF_PRIO_HIGH       = 4,   /* Fast control          */
    RAF_PRIO_REALTIME   = 5,   /* Time-critical         */
} raf_priority_t;

typedef enum {
    RAF_CORE_0   = 0,
    RAF_CORE_1   = 1,
    RAF_CORE_ANY = -1,         /* tskNO_AFFINITY */
} raf_core_t;

typedef void (*raf_task_callback_t)(void *arg);

/**
 * @brief Task configuration.
 *
 * Field yang wajib: `name`, `period_ms`, `callback`.
 * Field lain boleh 0 -> memakai default.
 *
 * PENTING: `priority = 0` TIDAK berarti "default", melainkan invalid.
 * Isi eksplisit RAF_PRIO_* dan RAF_CORE_*. `core = RAF_CORE_0` (0)
 * berarti di-pin ke core 0, bukan "any".
 */
typedef struct {
    char                 name[RAF_TASK_NAME_MAX_LEN];
    uint32_t             period_ms;      /* wajib > 0, minimal 1 tick   */
    uint32_t             phase_ms;       /* default: 0                  */
    uint32_t             deadline_ms;    /* default: 0 (= no check)     */
    raf_priority_t       priority;       /* 1..5, default: 1 jika 0    */
    raf_core_t           core;           /* default: pin core 0         */
    uint32_t             stack_size;     /* default: RAF_CONFIG_DEFAULT_STACK_SIZE */
    raf_task_callback_t  callback;       /* wajib                       */
    void                *arg;            /* default: NULL               */
    bool                 enabled_on_boot;/* default: false              */
} raf_task_config_t;

/**
 * @brief Runtime statistics per task.
 *
 * STABILITY: EXTENDED (v1.x). Field baru hanya boleh ditambah di akhir.
 *
 * `stack_high_water` = sisa stack minimum dalam byte
 * (di ESP-IDF `StackType_t` adalah `uint8_t`).
 */
typedef struct {
    raf_task_id_t id;
    char          name[RAF_TASK_NAME_MAX_LEN];
    bool          enabled;

    uint32_t      execution_count;
    uint32_t      execution_overruns;   /* durasi > deadline_ms          */
    uint32_t      deadline_misses;      /* selesai setelah deadline       */
    uint32_t      missed_periods;       /* perioda terlewat               */

    uint32_t      min_exec_us;
    uint32_t      max_exec_us;
    uint32_t      avg_exec_us;
    uint32_t      last_exec_us;
    uint32_t      max_jitter_us;
    uint32_t      stack_high_water;
} raf_task_stats_t;

/* ============================================================
 * Lifecycle API
 * ============================================================ */

/**
 * @brief Inisialisasi scheduler (mutex, WDT, slot).
 *
 * STABILITY: STABLE (v1.x). Perubahan breaking hanya di v2.0.
 *
 * Boleh dipanggil saat state UNINITIALIZED atau STOPPED.
 * Panggilan kedua saat sudah INITIALIZED/RUNNING mengembalikan
 * ESP_ERR_INVALID_STATE.
 */
esp_err_t raf_init(void);

/**
 * @brief Daftarkan satu task. Hanya valid sebelum raf_start().
 *
 * STABILITY: STABLE (v1.x).
 *
 * @param config        Konfigurasi task (di-copy, tidak disimpan pointer-nya).
 * @param out_task_id   Opsional; menerima ID task (mulai dari 1).
 *
 * @retval ESP_OK                task terdaftar
 * @retval ESP_ERR_INVALID_ARG   callback NULL, period < 1 tick, deadline > period,
 *                               priority di luar 1..5, atau stack < 2048
 * @retval ESP_ERR_INVALID_STATE dipanggil sebelum raf_init() atau setelah raf_start()
 * @retval ESP_ERR_NO_MEM        slot task penuh (RAF_TASK_MAX)
 */
esp_err_t raf_task_register(const raf_task_config_t *config,
                            raf_task_id_t *out_task_id);

/**
 * @brief Buat semua task FreeRTOS yang sudah terdaftar.
 *
 * STABILITY: STABLE (v1.x).
 *
 * Jika salah satu task gagal dibuat, task yang sudah dibuat dihapus
 * dan state menjadi ERROR.
 */
esp_err_t raf_start(void);

/**
 * @brief Hentikan semua task dan bersihkan resource.
 *
 * STABILITY: STABLE (v1.x).
 *
 * Hanya valid saat RUNNING. Tidak boleh dipanggil dari dalam callback
 * task framework (mengembalikan ESP_ERR_INVALID_STATE).
 *
 * Menunggu task keluar dengan timeout max_period + 1000 ms.
 * Sukses -> state STOPPED, slot dibersihkan, raf_init() boleh dipanggil lagi.
 */
esp_err_t raf_stop(void);

raf_scheduler_state_t raf_get_state(void);

/* ============================================================
 * Lookup
 * ============================================================ */

/** @brief Jumlah task yang terdaftar. */
size_t raf_get_task_count(void);

/**
 * @brief Cari task ID berdasarkan nama.
 *
 * @return ESP_OK, ESP_ERR_INVALID_ARG, atau ESP_ERR_NOT_FOUND.
 */
esp_err_t raf_get_task_id_by_name(const char *name, raf_task_id_t *out_id);

/* ============================================================
 * Runtime Control
 * ============================================================ */

esp_err_t raf_task_enable(raf_task_id_t id);
esp_err_t raf_task_disable(raf_task_id_t id);
esp_err_t raf_task_enable_by_name(const char *name);
esp_err_t raf_task_disable_by_name(const char *name);

/**
 * @brief Ubah perioda task saat berjalan.
 *
 * Perioda baru berlaku pada iterasi berikutnya. `deadline_ms` yang
 * sudah ada harus tetap <= perioda baru.
 */
esp_err_t raf_task_set_period(raf_task_id_t id, uint32_t period_ms);

/** @brief Salin konfigurasi task yang sedang dipakai. */
esp_err_t raf_task_get_config(raf_task_id_t id, raf_task_config_t *out_cfg);

/* ============================================================
 * Statistics & Profiling
 * ============================================================ */

esp_err_t raf_task_get_stats(raf_task_id_t id, raf_task_stats_t *out);
esp_err_t raf_task_get_stats_by_name(const char *name, raf_task_stats_t *out);
esp_err_t raf_reset_metrics(raf_task_id_t id);
esp_err_t raf_reset_all_metrics(void);
void      raf_print_stats(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_CORE_RAF_SCHEDULER_H_ */
