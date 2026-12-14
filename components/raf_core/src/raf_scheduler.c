/*
 * raf_scheduler.c
 *
 *  RAF Core - Task Scheduler Implementation
 *  Created on: 4 Sept 2026
 *      Author: Rafdi
 */

#include "raf_scheduler.h"

static const char *TAG = "RAF_SCHED";

/* ============================================================
 * Internal Task Slot
 * ============================================================ */
typedef struct {
    raf_task_id_t         id;
    raf_task_config_t     config;
    TaskHandle_t          handle;

    volatile bool         enabled;

    uint32_t              execution_count;
    uint32_t              execution_overruns;
    uint32_t              deadline_misses;
    uint32_t              missed_periods;

    uint32_t              min_exec_us;
    uint32_t              max_exec_us;
    uint64_t              total_exec_us;
    uint32_t              last_exec_us;
    uint32_t              max_jitter_us;

    SemaphoreHandle_t     lock;
    bool                  is_used;
} raf_slot_t;

static raf_slot_t              s_slots[RAF_TASK_MAX];
static size_t                  s_task_count    = 0;
static volatile raf_scheduler_state_t s_state   = RAF_STATE_UNINITIALIZED;
static SemaphoreHandle_t       s_registry_lock = NULL;

/* Flag global: diminta berhenti oleh raf_stop() */
static volatile bool           s_stop_request  = false;

/* ============================================================
 * Helper: validasi ID
 * ============================================================ */
static inline raf_slot_t *raf_slot_by_id(raf_task_id_t id)
{
    if (id == 0 || (size_t)id > s_task_count) return NULL;
    raf_slot_t *slot = &s_slots[id - 1];
    return (slot->is_used && slot->lock != NULL) ? slot : NULL;
}

/* ============================================================
 * WDT Helper
 * ============================================================ */
static esp_err_t raf_wdt_configure(uint32_t timeout_ms)
{
    esp_task_wdt_config_t cfg = {
        .timeout_ms     = timeout_ms,
        .idle_core_mask = (uint32_t)RAF_CONFIG_WDT_IDLE_CORE_MASK,
        .trigger_panic  = (RAF_CONFIG_WDT_TRIGGER_PANIC != 0),
    };

    esp_err_t err = esp_task_wdt_reconfigure(&cfg);
    if (err != ESP_OK) {
        /* Belum diinisialisasi? Coba init. */
        err = esp_task_wdt_init(&cfg);
    }

    if (err == ESP_OK) {
        ESP_LOGI(TAG, "WDT: timeout %lu ms, idle_mask 0x%lx, panic=%d",
                 (unsigned long)timeout_ms,
                 (unsigned long)RAF_CONFIG_WDT_IDLE_CORE_MASK,
                 RAF_CONFIG_WDT_TRIGGER_PANIC);
    } else {
        ESP_LOGE(TAG, "WDT config failed: %s", esp_err_to_name(err));
    }
    return err;
}

/* ============================================================
 * Validation
 * ============================================================ */
static esp_err_t raf_validate(const raf_task_config_t *cfg)
{
    if (cfg == NULL || cfg->callback == NULL) {
        ESP_LOGE(TAG, "Invalid: cfg or callback NULL");
        return ESP_ERR_INVALID_ARG;
    }
    if (cfg->name[0] == '\0') {
        ESP_LOGE(TAG, "Invalid: name empty");
        return ESP_ERR_INVALID_ARG;
    }
    if (cfg->period_ms == 0) {
        ESP_LOGE(TAG, "Invalid: period_ms = 0");
        return ESP_ERR_INVALID_ARG;
    }
    if (pdMS_TO_TICKS(cfg->period_ms) == 0) {
        ESP_LOGE(TAG, "Invalid: period_ms %lu < 1 tick",
                 (unsigned long)cfg->period_ms);
        return ESP_ERR_INVALID_ARG;
    }
    if (cfg->deadline_ms > 0 && cfg->deadline_ms > cfg->period_ms) {
        ESP_LOGE(TAG, "Invalid: deadline (%lu) > period (%lu)",
                 (unsigned long)cfg->deadline_ms,
                 (unsigned long)cfg->period_ms);
        return ESP_ERR_INVALID_ARG;
    }
    if (cfg->priority < RAF_PRIO_BACKGROUND ||
        cfg->priority > RAF_PRIO_REALTIME) {
        ESP_LOGE(TAG, "Invalid: priority %d out of range (1..5)",
                 (int)cfg->priority);
        return ESP_ERR_INVALID_ARG;
    }
    if (cfg->stack_size > 0 && cfg->stack_size < 2048) {
        ESP_LOGE(TAG, "Invalid: stack_size %lu too small (min 2048)",
                 (unsigned long)cfg->stack_size);
        return ESP_ERR_INVALID_ARG;
    }
    if (cfg->core != RAF_CORE_0 && cfg->core != RAF_CORE_1 &&
        cfg->core != RAF_CORE_ANY) {
        ESP_LOGE(TAG, "Invalid: core %d", (int)cfg->core);
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

/* ============================================================
 * Helper: tunggu sampai tick target (dipecah chunk agar raf_stop()
 * bisa menghentikan task dalam waktu wajar walau perioda panjang).
 * ============================================================ */
static void raf_wait_until(TickType_t target_tick)
{
    TickType_t chunk = pdMS_TO_TICKS(100);

    if (chunk == 0) chunk = 1;

    while (!s_stop_request) {
        TickType_t now    = xTaskGetTickCount();
        int32_t    remain = (int32_t)(target_tick - now);

        if (remain <= 0) break;

        vTaskDelay(((TickType_t)remain > chunk) ? chunk : (TickType_t)remain);
    }
}

/* ============================================================
 * Task Wrapper - the heart of the scheduler
 * ============================================================ */
static void raf_task_wrapper(void *arg)
{
    raf_slot_t *slot = (raf_slot_t *)arg;

    /* Phase delay (stagger tasks to avoid CPU burst at boot).
     * Memakai raf_wait_until agar raf_stop() tetap responsif. */
    if (slot->config.phase_ms > 0) {
        raf_wait_until(xTaskGetTickCount() +
                       pdMS_TO_TICKS(slot->config.phase_ms));
    }

#if RAF_CONFIG_WDT_ENABLED
    esp_task_wdt_add(NULL);
#endif

    TickType_t x_last_wake = xTaskGetTickCount();
    int64_t    expected_us = esp_timer_get_time();
    bool       was_enabled = false;

    while (!s_stop_request) {
        bool     en;
        uint32_t period_ms;
        uint32_t deadline_ms;

        /* Baca state di bawah mutex slot */
        xSemaphoreTake(slot->lock, portMAX_DELAY);
        en          = slot->enabled;
        period_ms   = slot->config.period_ms;
        deadline_ms = slot->config.deadline_ms;
        xSemaphoreGive(slot->lock);

        const TickType_t x_freq    = pdMS_TO_TICKS(period_ms);
        const int64_t    period_us = (int64_t)period_ms * 1000LL;

        /* Handle enable/disable transitions */
        if (en && !was_enabled) {
            expected_us = esp_timer_get_time();
            x_last_wake = xTaskGetTickCount();
            was_enabled = true;
        } else if (!en) {
            expected_us = esp_timer_get_time();
            was_enabled = false;
        }

        if (en) {
            int64_t start_us = esp_timer_get_time();

            slot->config.callback(slot->config.arg);

            int64_t end_us  = esp_timer_get_time();
            uint32_t exec_us = (uint32_t)(end_us - start_us);

            /* Jitter: selisih absolut start aktual vs jadwal */
            int64_t jitter = start_us - expected_us;
            if (jitter < 0) jitter = -jitter;

            xSemaphoreTake(slot->lock, portMAX_DELAY);

            slot->execution_count++;
            slot->last_exec_us   = exec_us;
            slot->total_exec_us += exec_us;

            if (exec_us < slot->min_exec_us) slot->min_exec_us = exec_us;
            if (exec_us > slot->max_exec_us) slot->max_exec_us = exec_us;
            if ((uint32_t)jitter > slot->max_jitter_us) {
                slot->max_jitter_us = (uint32_t)jitter;
            }

            /* Overrun: durasi callback melebihi deadline */
            if (deadline_ms > 0 &&
                exec_us > (uint32_t)(deadline_ms * 1000UL)) {
                slot->execution_overruns++;
            }

            /* Deadline miss: selesai setelah expected + deadline */
            if (deadline_ms > 0) {
                int64_t deadline_us = expected_us +
                                      (int64_t)deadline_ms * 1000LL;
                if (end_us > deadline_us) {
                    slot->deadline_misses++;
                }
            }

            xSemaphoreGive(slot->lock);
        }

#if RAF_CONFIG_WDT_ENABLED
        esp_task_wdt_reset();
#endif

        /* Jadwal berikutnya */
        raf_wait_until(x_last_wake + x_freq);
        x_last_wake += x_freq;

        if (en) {
            expected_us += period_us;
        }

        /* Deteksi perioda terlewat: wake-up tertunda >= 1 perioda.
         * Jadwal di-resync supaya tidak terjadi "catch-up burst". */
        TickType_t now  = xTaskGetTickCount();
        TickType_t late = now - x_last_wake;

        if (late >= x_freq) {
            uint32_t missed = (uint32_t)(late / x_freq);

            xSemaphoreTake(slot->lock, portMAX_DELAY);
            slot->missed_periods += missed;
            xSemaphoreGive(slot->lock);

            x_last_wake = now;
            if (en) expected_us = esp_timer_get_time();
        }
    }

    /* ===== Shutdown ===== */
#if RAF_CONFIG_WDT_ENABLED
    esp_task_wdt_delete(NULL);
#endif

    xSemaphoreTake(slot->lock, portMAX_DELAY);
    slot->handle = NULL;
    xSemaphoreGive(slot->lock);

    vTaskDelete(NULL);
}

/* ============================================================
 * Public API
 * ============================================================ */

esp_err_t raf_init(void)
{
    if (s_state != RAF_STATE_UNINITIALIZED && s_state != RAF_STATE_STOPPED) {
        ESP_LOGE(TAG, "raf_init: invalid state %d", (int)s_state);
        return ESP_ERR_INVALID_STATE;
    }

    memset(s_slots, 0, sizeof(s_slots));
    s_task_count   = 0;
    s_stop_request = false;

    s_registry_lock = xSemaphoreCreateMutex();
    if (s_registry_lock == NULL) {
        s_state = RAF_STATE_ERROR;
        ESP_LOGE(TAG, "Failed to create registry mutex");
        return ESP_ERR_NO_MEM;
    }

#if RAF_CONFIG_WDT_ENABLED
    esp_err_t err = raf_wdt_configure(RAF_CONFIG_WDT_TIMEOUT_MS);
    if (err != ESP_OK) {
        vSemaphoreDelete(s_registry_lock);
        s_registry_lock = NULL;
        s_state = RAF_STATE_ERROR;
        return err;
    }
#else
    ESP_LOGW(TAG, "Task WDT disabled by RAF_CONFIG_WDT_ENABLED=0");
#endif

    s_state = RAF_STATE_INITIALIZED;
    ESP_LOGI(TAG, "RAF Core initialized");
    return ESP_OK;
}

esp_err_t raf_task_register(const raf_task_config_t *config,
                            raf_task_id_t *out_task_id)
{
    if (s_state != RAF_STATE_INITIALIZED &&
        s_state != RAF_STATE_REGISTERING) {
        ESP_LOGE(TAG, "raf_task_register: invalid state %d", (int)s_state);
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = raf_validate(config);
    if (err != ESP_OK) return err;

    xSemaphoreTake(s_registry_lock, portMAX_DELAY);

    if (s_task_count >= RAF_TASK_MAX) {
        xSemaphoreGive(s_registry_lock);
        ESP_LOGE(TAG, "Task table full (%d)", RAF_TASK_MAX);
        return ESP_ERR_NO_MEM;
    }

    raf_slot_t *slot = &s_slots[s_task_count];
    memset(slot, 0, sizeof(raf_slot_t));

    /* Copy config dengan jaminan nama null-terminated */
    memcpy(&slot->config, config, sizeof(raf_task_config_t));
    slot->config.name[RAF_TASK_NAME_MAX_LEN - 1] = '\0';

    slot->id          = (raf_task_id_t)(s_task_count + 1);
    slot->enabled     = config->enabled_on_boot;
    slot->min_exec_us = UINT32_MAX;

    slot->lock = xSemaphoreCreateMutex();
    if (slot->lock == NULL) {
        memset(slot, 0, sizeof(raf_slot_t));
        xSemaphoreGive(s_registry_lock);
        ESP_LOGE(TAG, "Failed to create mutex for task '%s'",
                 config->name);
        return ESP_ERR_NO_MEM;
    }

    slot->is_used = true;
    if (out_task_id) *out_task_id = slot->id;

    s_task_count++;
    s_state = RAF_STATE_REGISTERING;

    xSemaphoreGive(s_registry_lock);

    ESP_LOGI(TAG, "Task #%u '%s' registered (period=%lu ms, phase=%lu ms)",
             slot->id, slot->config.name,
             (unsigned long)slot->config.period_ms,
             (unsigned long)slot->config.phase_ms);

    return ESP_OK;
}

esp_err_t raf_start(void)
{
    if (s_state != RAF_STATE_REGISTERING &&
        s_state != RAF_STATE_INITIALIZED) {
        ESP_LOGE(TAG, "raf_start: invalid state %d", (int)s_state);
        return ESP_ERR_INVALID_STATE;
    }

    s_stop_request = false;

#if RAF_CONFIG_WDT_ENABLED
    /* Auto-expand WDT if some task period exceeds base timeout */
    uint32_t max_period = 0;
    for (size_t i = 0; i < s_task_count; i++) {
        if (s_slots[i].config.period_ms > max_period) {
            max_period = s_slots[i].config.period_ms;
        }
    }

    uint32_t wdt_timeout = RAF_CONFIG_WDT_TIMEOUT_MS;

#if RAF_CONFIG_WDT_AUTO_EXPAND
    uint32_t min_required = max_period + RAF_CONFIG_WDT_GRACE_MARGIN_MS;
    if (wdt_timeout < min_required) {
        ESP_LOGW(TAG, "WDT auto-expand: %lu -> %lu ms",
                 (unsigned long)wdt_timeout,
                 (unsigned long)min_required);
        wdt_timeout = min_required;
    }
#endif

    esp_err_t wdt_err = raf_wdt_configure(wdt_timeout);
    if (wdt_err != ESP_OK) {
        s_state = RAF_STATE_ERROR;
        return wdt_err;
    }
#endif

    xSemaphoreTake(s_registry_lock, portMAX_DELAY);

    size_t created = 0;
    for (size_t i = 0; i < s_task_count; i++) {
        raf_slot_t *slot = &s_slots[i];

        uint32_t   stack = (slot->config.stack_size > 0)
                           ? slot->config.stack_size
                           : RAF_CONFIG_DEFAULT_STACK_SIZE;
        BaseType_t core  = (slot->config.core == RAF_CORE_ANY)
                           ? tskNO_AFFINITY
                           : (BaseType_t)slot->config.core;
        TaskHandle_t handle = NULL;

        BaseType_t r = xTaskCreatePinnedToCore(
            raf_task_wrapper,
            slot->config.name,
            stack,
            (void *)slot,
            slot->config.priority,
            &handle,
            core);

        if (r != pdPASS) {
            ESP_LOGE(TAG, "Failed to create task: %s", slot->config.name);
            /* Rollback */
            for (size_t j = 0; j < created; j++) {
                if (s_slots[j].handle) {
                    vTaskDelete(s_slots[j].handle);
                    s_slots[j].handle = NULL;
                }
            }
            s_state = RAF_STATE_ERROR;
            xSemaphoreGive(s_registry_lock);
            return ESP_FAIL;
        }

        xSemaphoreTake(slot->lock, portMAX_DELAY);
        slot->handle = handle;
        xSemaphoreGive(slot->lock);

        created++;
    }

    s_state = RAF_STATE_RUNNING;
    xSemaphoreGive(s_registry_lock);

    ESP_LOGI(TAG, "RAF running - %zu task(s) active", s_task_count);
    return ESP_OK;
}

esp_err_t raf_stop(void)
{
    if (s_state != RAF_STATE_RUNNING) {
        return ESP_ERR_INVALID_STATE;
    }

    /* Jangan biarkan task framework menghentikan dirinya sendiri */
    TaskHandle_t self = xTaskGetCurrentTaskHandle();
    for (size_t i = 0; i < s_task_count; i++) {
        if (s_slots[i].handle == self) {
            ESP_LOGE(TAG, "raf_stop: tidak boleh dipanggil dari callback task");
            return ESP_ERR_INVALID_STATE;
        }
    }

    s_stop_request = true;

    /* Tunggu semua task keluar */
    uint32_t max_period = 0;
    for (size_t i = 0; i < s_task_count; i++) {
        if (s_slots[i].config.period_ms > max_period) {
            max_period = s_slots[i].config.period_ms;
        }
    }
    const TickType_t timeout = pdMS_TO_TICKS(max_period + 1000);
    const TickType_t start   = xTaskGetTickCount();

    while (1) {
        bool all_done = true;

        for (size_t i = 0; i < s_task_count; i++) {
            bool has_handle;

            xSemaphoreTake(s_slots[i].lock, portMAX_DELAY);
            has_handle = (s_slots[i].handle != NULL);
            xSemaphoreGive(s_slots[i].lock);

            if (has_handle) {
                all_done = false;
                break;
            }
        }

        if (all_done) break;

        if ((xTaskGetTickCount() - start) > timeout) {
            ESP_LOGE(TAG, "raf_stop timeout (%lu ms) - task masih berjalan",
                     (unsigned long)(max_period + 1000));
            s_stop_request = false;
            return ESP_ERR_TIMEOUT;
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }

    /* Cleanup: hapus mutex slot, kosongkan tabel */
    if (s_registry_lock != NULL) {
        xSemaphoreTake(s_registry_lock, portMAX_DELAY);
    }

    for (size_t i = 0; i < s_task_count; i++) {
        if (s_slots[i].lock != NULL) {
            vSemaphoreDelete(s_slots[i].lock);
        }
        memset(&s_slots[i], 0, sizeof(raf_slot_t));
    }
    s_task_count = 0;

    if (s_registry_lock != NULL) {
        xSemaphoreGive(s_registry_lock);
        vSemaphoreDelete(s_registry_lock);
        s_registry_lock = NULL;
    }

    s_stop_request = false;
    s_state        = RAF_STATE_STOPPED;

    ESP_LOGI(TAG, "RAF stopped");
    return ESP_OK;
}

raf_scheduler_state_t raf_get_state(void)
{
    return s_state;
}

size_t raf_get_task_count(void)
{
    return s_task_count;
}

esp_err_t raf_get_task_id_by_name(const char *name, raf_task_id_t *out_id)
{
    if (name == NULL || name[0] == '\0' || out_id == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    for (size_t i = 0; i < s_task_count; i++) {
        if (s_slots[i].is_used &&
            strncmp(s_slots[i].config.name, name,
                    RAF_TASK_NAME_MAX_LEN) == 0) {
            *out_id = s_slots[i].id;
            return ESP_OK;
        }
    }
    return ESP_ERR_NOT_FOUND;
}

/* ============================================================
 * Runtime Control
 * ============================================================ */

esp_err_t raf_task_enable(raf_task_id_t id)
{
    raf_slot_t *slot = raf_slot_by_id(id);
    if (slot == NULL) return ESP_ERR_INVALID_ARG;

    xSemaphoreTake(slot->lock, portMAX_DELAY);
    slot->enabled = true;
    xSemaphoreGive(slot->lock);
    return ESP_OK;
}

esp_err_t raf_task_disable(raf_task_id_t id)
{
    raf_slot_t *slot = raf_slot_by_id(id);
    if (slot == NULL) return ESP_ERR_INVALID_ARG;

    xSemaphoreTake(slot->lock, portMAX_DELAY);
    slot->enabled = false;
    xSemaphoreGive(slot->lock);
    return ESP_OK;
}

esp_err_t raf_task_enable_by_name(const char *name)
{
    raf_task_id_t id;
    esp_err_t err = raf_get_task_id_by_name(name, &id);
    if (err != ESP_OK) return err;
    return raf_task_enable(id);
}

esp_err_t raf_task_disable_by_name(const char *name)
{
    raf_task_id_t id;
    esp_err_t err = raf_get_task_id_by_name(name, &id);
    if (err != ESP_OK) return err;
    return raf_task_disable(id);
}

esp_err_t raf_task_set_period(raf_task_id_t id, uint32_t period_ms)
{
    raf_slot_t *slot = raf_slot_by_id(id);
    if (slot == NULL) return ESP_ERR_INVALID_ARG;

    if (period_ms == 0 || pdMS_TO_TICKS(period_ms) == 0) {
        ESP_LOGE(TAG, "set_period: %lu ms < 1 tick",
                 (unsigned long)period_ms);
        return ESP_ERR_INVALID_ARG;
    }

    xSemaphoreTake(slot->lock, portMAX_DELAY);

    if (slot->config.deadline_ms > 0 &&
        slot->config.deadline_ms > period_ms) {
        xSemaphoreGive(slot->lock);
        ESP_LOGE(TAG, "set_period: deadline %lu > period %lu",
                 (unsigned long)slot->config.deadline_ms,
                 (unsigned long)period_ms);
        return ESP_ERR_INVALID_ARG;
    }

    slot->config.period_ms = period_ms;

    ESP_LOGI(TAG, "Task #%u '%s' period -> %lu ms",
             slot->id, slot->config.name, (unsigned long)period_ms);

    xSemaphoreGive(slot->lock);

    return ESP_OK;
}

esp_err_t raf_task_get_config(raf_task_id_t id, raf_task_config_t *out_cfg)
{
    if (out_cfg == NULL) return ESP_ERR_INVALID_ARG;

    raf_slot_t *slot = raf_slot_by_id(id);
    if (slot == NULL) return ESP_ERR_INVALID_ARG;

    xSemaphoreTake(slot->lock, portMAX_DELAY);
    memcpy(out_cfg, &slot->config, sizeof(raf_task_config_t));
    xSemaphoreGive(slot->lock);

    return ESP_OK;
}

/* ============================================================
 * Stats
 * ============================================================ */

esp_err_t raf_task_get_stats(raf_task_id_t id, raf_task_stats_t *out)
{
    if (out == NULL) return ESP_ERR_INVALID_ARG;

    raf_slot_t *slot = raf_slot_by_id(id);
    if (slot == NULL) return ESP_ERR_INVALID_ARG;

    memset(out, 0, sizeof(*out));

    xSemaphoreTake(slot->lock, portMAX_DELAY);

    out->id                 = slot->id;
    strncpy(out->name, slot->config.name, RAF_TASK_NAME_MAX_LEN - 1);
    out->name[RAF_TASK_NAME_MAX_LEN - 1] = '\0';
    out->enabled            = slot->enabled;
    out->execution_count    = slot->execution_count;
    out->execution_overruns = slot->execution_overruns;
    out->deadline_misses    = slot->deadline_misses;
    out->missed_periods     = slot->missed_periods;
    out->min_exec_us        = (slot->min_exec_us == UINT32_MAX)
                             ? 0 : slot->min_exec_us;
    out->max_exec_us        = slot->max_exec_us;
    out->last_exec_us       = slot->last_exec_us;
    out->avg_exec_us        = (slot->execution_count > 0)
                             ? (uint32_t)(slot->total_exec_us /
                                          slot->execution_count)
                             : 0;
    out->max_jitter_us      = slot->max_jitter_us;
    out->stack_high_water   = (slot->handle != NULL)
                             ? (uint32_t)uxTaskGetStackHighWaterMark(slot->handle)
                             : 0;

    xSemaphoreGive(slot->lock);
    return ESP_OK;
}

esp_err_t raf_task_get_stats_by_name(const char *name, raf_task_stats_t *out)
{
    raf_task_id_t id;
    esp_err_t err = raf_get_task_id_by_name(name, &id);
    if (err != ESP_OK) return err;
    return raf_task_get_stats(id, out);
}

esp_err_t raf_reset_metrics(raf_task_id_t id)
{
    raf_slot_t *slot = raf_slot_by_id(id);
    if (slot == NULL) return ESP_ERR_INVALID_ARG;

    xSemaphoreTake(slot->lock, portMAX_DELAY);
    slot->execution_count    = 0;
    slot->execution_overruns = 0;
    slot->deadline_misses    = 0;
    slot->missed_periods     = 0;
    slot->min_exec_us        = UINT32_MAX;
    slot->max_exec_us        = 0;
    slot->total_exec_us      = 0;
    slot->last_exec_us       = 0;
    slot->max_jitter_us      = 0;
    xSemaphoreGive(slot->lock);

    return ESP_OK;
}

esp_err_t raf_reset_all_metrics(void)
{
    for (size_t i = 0; i < s_task_count; i++) {
        esp_err_t err = raf_reset_metrics((raf_task_id_t)(i + 1));
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

void raf_print_stats(void)
{
    ESP_LOGI(TAG, "=============== RAF METRICS ===============");
    ESP_LOGI(TAG, "%-3s %-10s %-3s %-8s %-8s %-8s %-8s %-8s %-8s",
             "ID", "Name", "En", "Min(us)", "Avg(us)", "Max(us)",
             "Jitter", "Overrun", "MissPer");
    ESP_LOGI(TAG, "-------------------------------------------");

    for (size_t i = 0; i < s_task_count; i++) {
        raf_task_stats_t st;
        if (raf_task_get_stats((raf_task_id_t)(i + 1), &st) == ESP_OK) {
            ESP_LOGI(TAG, "%-3" PRIu16 " %-10s %-3s %-8" PRIu32
                          " %-8" PRIu32 " %-8" PRIu32
                          " %-8" PRIu32 " %-8" PRIu32 " %-8" PRIu32,
                     st.id, st.name, st.enabled ? "Y" : "N",
                     st.min_exec_us, st.avg_exec_us, st.max_exec_us,
                     st.max_jitter_us, st.execution_overruns,
                     st.missed_periods);
        }
    }
    ESP_LOGI(TAG, "===========================================");
}
