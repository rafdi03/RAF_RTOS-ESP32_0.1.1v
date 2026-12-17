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
 * @brief Scheduler state.
 *
 * Normal lifecycle:
 *   UNINITIALIZED -> INITIALIZED -> REGISTERING -> RUNNING
 *   RUNNING -> (raf_stop) -> STOPPED -> (raf_init) -> INITIALIZED ...
 *
 * ERROR = fatal condition (mutex/WDT/task creation failed). Cannot proceed
 * without a reset, except via raf_stop() if still RUNNING.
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
 * Required fields: `name`, `period_ms`, `callback`.
 * Other fields may be 0 to use defaults.
 *
 * IMPORTANT: `priority = 0` does NOT mean "default"; it is invalid.
 * Explicitly specify RAF_PRIO_* and RAF_CORE_*. `core = RAF_CORE_0` (0)
 * means pinned to core 0, not "any".
 */
typedef struct {
    char                 name[RAF_TASK_NAME_MAX_LEN];
    uint32_t             period_ms;      /* required > 0, minimum 1 tick */
    uint32_t             phase_ms;       /* default: 0                   */
    uint32_t             deadline_ms;    /* default: 0 (= no check)      */
    raf_priority_t       priority;       /* 1..5, default: 1 if 0        */
    raf_core_t           core;           /* default: pinned to core 0    */
    uint32_t             stack_size;     /* default: RAF_CONFIG_DEFAULT_STACK_SIZE */
    raf_task_callback_t  callback;       /* required                     */
    void                *arg;            /* default: NULL                */
    bool                 enabled_on_boot;/* default: false               */
} raf_task_config_t;

/**
 * @brief Runtime statistics per task.
 *
 * STABILITY: EXTENDED (v1.x). New fields may only be appended at the end.
 *
 * `stack_high_water` = minimum remaining stack in bytes
 * (in ESP-IDF `StackType_t` is `uint8_t`).
 */
typedef struct {
    raf_task_id_t id;
    char          name[RAF_TASK_NAME_MAX_LEN];
    bool          enabled;

    uint32_t      execution_count;
    uint32_t      execution_overruns;   /* duration > deadline_ms         */
    uint32_t      deadline_misses;      /* finished after deadline        */
    uint32_t      missed_periods;       /* skipped periods                */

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
 * @brief Initialize the scheduler (mutex, WDT, slots).
 *
 * STABILITY: STABLE (v1.x). Breaking changes only in v2.0.
 *
 * May be called when in UNINITIALIZED or STOPPED state.
 * A second call while already INITIALIZED/RUNNING returns
 * ESP_ERR_INVALID_STATE.
 */
esp_err_t raf_init(void);

/**
 * @brief Register a single task. Only valid before raf_start().
 *
 * STABILITY: STABLE (v1.x).
 *
 * @param config        Task configuration (copied, pointer is not retained).
 * @param out_task_id   Optional; receives the task ID (starting from 1).
 *
 * @retval ESP_OK                task registered
 * @retval ESP_ERR_INVALID_ARG   NULL callback, period < 1 tick, deadline > period,
 *                               priority outside 1..5, or stack < 2048
 * @retval ESP_ERR_INVALID_STATE called before raf_init() or after raf_start()
 * @retval ESP_ERR_NO_MEM        task slots full (RAF_TASK_MAX)
 */
esp_err_t raf_task_register(const raf_task_config_t *config,
                            raf_task_id_t *out_task_id);

/**
 * @brief Create all registered FreeRTOS tasks.
 *
 * STABILITY: STABLE (v1.x).
 *
 * If any task fails to be created, already-created tasks are deleted
 * and the state becomes ERROR.
 */
esp_err_t raf_start(void);

/**
 * @brief Stop all tasks and clean up resources.
 *
 * STABILITY: STABLE (v1.x).
 *
 * Only valid while RUNNING. Must not be called from inside a framework
 * task callback (returns ESP_ERR_INVALID_STATE).
 *
 * Waits for tasks to exit with timeout max_period + 1000 ms.
 * On success -> state STOPPED, slots cleared, raf_init() may be called again.
 */
esp_err_t raf_stop(void);

raf_scheduler_state_t raf_get_state(void);

/* ============================================================
 * Lookup
 * ============================================================ */

/** @brief Number of registered tasks. */
size_t raf_get_task_count(void);

/**
 * @brief Look up task ID by name.
 *
 * @return ESP_OK, ESP_ERR_INVALID_ARG, or ESP_ERR_NOT_FOUND.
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
 * @brief Change a task's period at runtime.
 *
 * The new period takes effect on the next iteration. Any existing
 * `deadline_ms` must remain <= the new period.
 */
esp_err_t raf_task_set_period(raf_task_id_t id, uint32_t period_ms);

/** @brief Copy the currently active task configuration. */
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
