/*
 * raf_app.h
 *
 *  RAF App - Generic Module Registration
 *  Created on: 30 Sept 2026
 *      Author: Rafdi
 *
 *  API to register a collection of application modules into the scheduler
 *  in a single call. Generic - does not know what sensors,
 *  DHT22, LCD, etc. are.
 */

#ifndef RAF_APP_RAF_APP_H_
#define RAF_APP_RAF_APP_H_

#include "esp_err.h"
#include "raf_core.h"
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================
 * Module Descriptor
 * ============================================================ */

/**
 * @brief Descriptor for a single application module.
 *
 * A module is a collection of:
 *   - init function (optional)
 *   - task configuration (optional)
 *
 * If `required = true` and init fails, the entire registration process
 * is aborted. If `required = false`, the module is skipped with a warning
 * (its task is also not registered).
 *
 * Element order in the array = init order = task ID order.
 */
typedef struct raf_module_s {
	const char *name;		 /* Module name (for logging)        */
	esp_err_t (*init)(void); /* Optional - called once           */
	raf_task_config_t task;	 /* NULL callback = no task          */
	bool required;			 /* true = fatal if init fails       */
} raf_module_t;

/* ============================================================
 * API
 * ============================================================ */

/**
 * @brief Register a collection of modules into the scheduler (without ID output).
 *
 * STABILITY: STABLE (v1.x). Breaking changes only in v2.0.
 *
 * For each module:
 *   1. If `init != NULL`, call init()
 *   2. If `task.callback != NULL`, register the task
 *
 * @param modules  Module array (must not be NULL)
 * @param count    Number of elements
 *
 * @return ESP_OK if all required modules succeed
 */
esp_err_t raf_app_register_modules(const raf_module_t *modules, size_t count);

/**
 * @brief Same as above, but returns the task ID per module.
 *
 * @param modules        Module array
 * @param count          Number of elements
 * @param ids_out        Optional; array to receive task IDs (may be NULL)
 * @param ids_capacity   Capacity of `ids_out`
 * @param registered_out Optional; number of modules successfully processed
 *
 * Modules without a task (NULL callback) or skipped because init failed
 * will be filled with `RAF_TASK_INVALID_ID`.
 *
 * @return ESP_OK if all required modules succeed
 */
esp_err_t raf_app_register_modules_ex(const raf_module_t *modules, size_t count,
									  raf_task_id_t *ids_out,
									  size_t ids_capacity,
									  size_t *registered_out);

#include "raf_app_isr.h"
#include "raf_app_runner.h"
#include "raf_services.h"

#ifdef __cplusplus
}
#endif

#endif /* RAF_APP_RAF_APP_H_ */
