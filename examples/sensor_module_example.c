/*
 * sensor_module_example.c
 *
 * RAF module template. This file is NOT built (reference only).
 * Copy the contents of this file into your own component, then register the module
 * in main.c.
 *
 * Pattern used:
 *   - init()      : hardware initialization, once, before the task is created
 *   - task()      : invoked every period_ms by the scheduler
 *   - stats       : read from other tasks / HTTP / console
 */

#include "raf_core.h"
#include "raf_app.h"
#include "raf_utils.h"
#include "esp_log.h"

static const char *TAG = "SENSOR";

/* ============================================================
 * Module state (static: no globals leak outside)
 * ============================================================ */
static raf_kalman1d_t s_kalman;
static raf_task_id_t  s_self_id = RAF_TASK_INVALID_ID;

/* ============================================================
 * Init - called once by raf_app_register_modules()
 * ============================================================ */
static esp_err_t sensor_init(void)
{
    /* Example: initialize I2C/SPI/ADC bus here.
     * Do not create tasks here - the scheduler creates them. */

    raf_kalman1d_init(&s_kalman, /*Q=*/0.01f, /*R=*/0.5f, /*x0=*/0.0f);

    ESP_LOGI(TAG, "sensor init OK");
    return ESP_OK;
}

/* ============================================================
 * Read hardware - separate from callback for easy unit testing
 * ============================================================ */
static float sensor_read_raw(void)
{
    /* Replace with actual reading (ADC, I2C, etc.). */
    return 25.0f;
}

/* ============================================================
 * Task callback - invoked by scheduler every period_ms
 * ============================================================ */
static void sensor_task(void *arg)
{
    (void)arg;

    float raw    = sensor_read_raw();
    float smooth = raf_kalman1d_update(&s_kalman, raw);

    /* Send to other modules via ring buffer (non-blocking).
     * Receiver must call raf_ringbuf_free() after receiving. */
    float payload[2] = { raw, smooth };
    if (!raf_ringbuf_send(payload, sizeof(payload), 0)) {
        /* Buffer full: never block inside a callback. Just log it. */
        ESP_LOGW(TAG, "ringbuf full, sample dropped");
    }
}

/* ============================================================
 * Example of reading statistics from another module
 * ============================================================ */
static void sensor_log_stats(void)
{
    raf_task_stats_t st;
    if (raf_task_get_stats(s_self_id, &st) == ESP_OK) {
        ESP_LOGI(TAG, "exec=%lu avg=%lu us max=%lu us jitter=%lu us miss=%lu",
                 (unsigned long)st.execution_count,
                 (unsigned long)st.avg_exec_us,
                 (unsigned long)st.max_exec_us,
                 (unsigned long)st.max_jitter_us,
                 (unsigned long)st.deadline_misses);
    }
}

/* ============================================================
 * Module descriptor - register in main.c
 * ============================================================ */
const raf_module_t sensor_module = {
    .name     = "sensor",
    .required = true,              /* init failure = boot failure, caught early */
    .init     = sensor_init,
    .task = {
        .name            = "sensor",   /* max 15 characters */
        .period_ms       = 500,
        .phase_ms        = 100,        /* stagger: avoid starting all tasks at once */
        .deadline_ms     = 300,        /* must be <= period_ms */
        .priority        = RAF_PRIO_MID,
        .core            = RAF_CORE_ANY,
        .stack_size      = 4096,
        .callback        = sensor_task,
        .arg             = NULL,
        .enabled_on_boot = true,
    },
};

/* In main.c:

   extern const raf_module_t sensor_module;
   static const raf_module_t *s_modules[] = { &sensor_module };
   ...
   ESP_ERROR_CHECK(raf_app_register_modules(s_modules, 1));

   Or, because raf_app uses an array of structs (not pointers), simply
   copy the literal above into the s_modules array in main.c.
*/
