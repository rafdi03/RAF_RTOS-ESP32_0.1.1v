/*
 * raf_config.h
 *
 *  RAF Framework - Compile-Time Configuration
 *  Created on: 19 Sept 2026
 *      Author: Rafdi
 *
 *  All framework configuration is centralized in this file.
 *  Users can override settings in two ways:
 *
 *   1. Edit the values directly below (simplest).
 *   2. Override via build flags:
 *        idf.py -DRAF_CONFIG_MAX_TASKS=16 build
 *
 *      Or in CMakeLists.txt:
 *        target_compile_definitions(${COMPONENT_LIB} PRIVATE
 *            RAF_CONFIG_MAX_TASKS=16
 *            RAF_CONFIG_WDT_TIMEOUT_MS=8000)
 */

#ifndef RAF_CORE_RAF_CONFIG_H_
#define RAF_CORE_RAF_CONFIG_H_

/* ============================================================
 * TASK CONFIGURATION
 * ============================================================ */

/**
 * @brief Maximum number of tasks that can be registered.
 *
 * Each task consumes ~150 bytes of RAM (slot struct) + stack_size.
 * 16 tasks x 3072 bytes = ~50 KB RAM. Ensure sufficient heap before
 * increasing this value.
 *
 * Valid range: 1 - 64.
 */
#ifndef RAF_CONFIG_MAX_TASKS
#define RAF_CONFIG_MAX_TASKS 32
#endif

/**
 * @brief Maximum task name length (including null terminator).
 *
 * Valid range: 8 - 64.
 */
#ifndef RAF_CONFIG_TASK_NAME_MAX_LEN
#define RAF_CONFIG_TASK_NAME_MAX_LEN 16
#endif

/**
 * @brief Default stack size per task (bytes).
 *
 * Used when `raf_task_config_t.stack_size == 0`.
 * 3072 bytes is sufficient for lightweight tasks (logging, sensor polling,
 * queue/ring buffer). Tasks using heavy printf, TLS, or JSON parsing
 * should use 4096 - 8192.
 *
 * Valid range: 2048 - 16384.
 */
#ifndef RAF_CONFIG_DEFAULT_STACK_SIZE
#define RAF_CONFIG_DEFAULT_STACK_SIZE 3072
#endif

/* ============================================================
 * WATCHDOG CONFIGURATION
 * ============================================================ */

/**
 * @brief Enable task watchdog (1 = enabled, 0 = disabled).
 *
 * Recommended: 1.
 * Disable only for debugging or if a task must never be reset by
 * the WDT (rare).
 */
#ifndef RAF_CONFIG_WDT_ENABLED
#define RAF_CONFIG_WDT_ENABLED 1
#endif

/**
 * @brief Default WDT timeout (ms).
 *
 * This value is the MINIMUM. If auto-expand is enabled (see below)
 * and a task has a longer period, the WDT timeout is automatically
 * extended.
 *
 * Safe range: 1000 - 30000 ms.
 */
#ifndef RAF_CONFIG_WDT_TIMEOUT_MS
#define RAF_CONFIG_WDT_TIMEOUT_MS 12000
#endif

/**
 * @brief Auto-expand WDT if any task has a long period.
 *
 * If 1 (default):
 *   WDT timeout = MAX(RAF_CONFIG_WDT_TIMEOUT_MS, max_period + grace)
 *
 * If 0:
 *   WDT timeout = RAF_CONFIG_WDT_TIMEOUT_MS (fixed)
 *   The user is responsible if any task has period > timeout.
 *   The framework will log a warning when this is detected.
 */
#ifndef RAF_CONFIG_WDT_AUTO_EXPAND
#define RAF_CONFIG_WDT_AUTO_EXPAND 1
#endif

/**
 * @brief Grace margin for auto-expand (ms).
 *
 * WDT timeout = max_period + margin when auto-expand is enabled.
 * Margin must be sufficient for one iteration of the slowest task.
 */
#ifndef RAF_CONFIG_WDT_GRACE_MARGIN_MS
#define RAF_CONFIG_WDT_GRACE_MARGIN_MS 3000
#endif

/**
 * @brief Behavior on WDT timeout (1 = panic/reboot, 0 = warning only).
 *
 * The framework overrides `CONFIG_ESP_TASK_WDT_PANIC` in sdkconfig
 * when `raf_init()` runs. Set to 0 during development if the device
 * should stay alive even when a task hangs.
 */
#ifndef RAF_CONFIG_WDT_TRIGGER_PANIC
#define RAF_CONFIG_WDT_TRIGGER_PANIC 1
#endif

/**
 * @brief Bitmask of cores whose idle tasks are watched by the WDT.
 *
 * 0        = idle tasks not watched (default; safe for high-priority
 *            tasks that consume CPU).
 * 0x1 / 0x2 / 0x3 = idle task on core 0 / core 1 / both watched.
 *
 * The framework overrides `CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPUx`.
 */
#ifndef RAF_CONFIG_WDT_IDLE_CORE_MASK
#define RAF_CONFIG_WDT_IDLE_CORE_MASK 0
#endif

/* ============================================================
 * COMPILE-TIME VALIDATION
 * ============================================================ */

#if RAF_CONFIG_MAX_TASKS < 1 || RAF_CONFIG_MAX_TASKS > 64
#error "RAF_CONFIG_MAX_TASKS must be between 1 and 64"
#endif

#if RAF_CONFIG_TASK_NAME_MAX_LEN < 8 || RAF_CONFIG_TASK_NAME_MAX_LEN > 64
#error "RAF_CONFIG_TASK_NAME_MAX_LEN must be between 8 and 64"
#endif

#if RAF_CONFIG_DEFAULT_STACK_SIZE < 2048 || RAF_CONFIG_DEFAULT_STACK_SIZE > 16384
#error "RAF_CONFIG_DEFAULT_STACK_SIZE must be between 2048 and 16384 bytes"
#endif

#if RAF_CONFIG_WDT_TIMEOUT_MS < 100
#error "RAF_CONFIG_WDT_TIMEOUT_MS must be at least 100 ms"
#endif

#if RAF_CONFIG_WDT_GRACE_MARGIN_MS < 100
#error "RAF_CONFIG_WDT_GRACE_MARGIN_MS must be at least 100 ms"
#endif

#if RAF_CONFIG_WDT_IDLE_CORE_MASK < 0 || RAF_CONFIG_WDT_IDLE_CORE_MASK > 3
#error "RAF_CONFIG_WDT_IDLE_CORE_MASK must be 0..3"
#endif

#endif /* RAF_CORE_RAF_CONFIG_H_ */
