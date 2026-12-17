/*
 * raf_logger.c
 *
 *  RAF Logger - Non-Blocking Modular Data Logger Implementation (Layer 3)
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#include "raf_logger.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "raf_hal_sys.h"
#include "raf_ringbuf.h"

static const char *TAG = "RAF_LOGGER";

#define LOGGER_DEFAULT_RB_BYTES   4096U
#define LOGGER_DEFAULT_MAX_BYTES  131072U
#define LOGGER_LINE_MAX           240U
#define LOGGER_TASK_STACK         4096U
#define LOGGER_BATCH_MAX          16U

static bool                      s_initialized = false;
static volatile bool             s_running = false;
static raf_rb_t                  s_rb = {0};
static SemaphoreHandle_t         s_file_lock = NULL;
static SemaphoreHandle_t         s_stat_lock = NULL;
static TaskHandle_t              s_task = NULL;
static raf_hal_storage_backend_t s_backend = RAF_STORAGE_FLASH;
static uint32_t                  s_max_file_bytes = LOGGER_DEFAULT_MAX_BYTES;
static char                      s_log_path[96];
static char                      s_bak_path[96];
static raf_logger_stats_t        s_stats;

static void update_file_size_locked(void)
{
    struct stat st;
    if (stat(s_log_path, &st) == 0) {
        s_stats.file_bytes = (uint32_t)st.st_size;
    } else {
        s_stats.file_bytes = 0U;
    }
}

static void rotate_if_needed_locked(void)
{
    update_file_size_locked();
    if (s_stats.file_bytes < s_max_file_bytes) {
        return;
    }

    (void)remove(s_bak_path);
    if (rename(s_log_path, s_bak_path) == 0) {
        s_stats.rotations++;
        s_stats.file_bytes = 0U;
        ESP_LOGI(TAG, "log rotation -> %s (rot#%lu)",
                 s_bak_path, (unsigned long)s_stats.rotations);
    }
}

static void logger_writer_task(void *arg)
{
    (void)arg;

    while (s_running) {
        size_t sz = 0;
        char *first = (char *)raf_rb_receive(&s_rb, &sz, 200);
        if (first == NULL) {
            continue;
        }

        xSemaphoreTake(s_file_lock, portMAX_DELAY);

        FILE *f = fopen(s_log_path, "a");
        if (f != NULL) {
            uint32_t batch_written = 0;

            if (fputs(first, f) >= 0) {
                batch_written++;
            }
            raf_rb_free(&s_rb, first);

            for (uint32_t i = 1; i < LOGGER_BATCH_MAX; i++) {
                size_t next_sz = 0;
                char *next = (char *)raf_rb_receive(&s_rb, &next_sz, 0);
                if (next == NULL) {
                    break;
                }
                if (fputs(next, f) >= 0) {
                    batch_written++;
                }
                raf_rb_free(&s_rb, next);
            }

            (void)fflush(f);
            (void)fclose(f);
            rotate_if_needed_locked();

            xSemaphoreTake(s_stat_lock, portMAX_DELAY);
            s_stats.written += batch_written;
            xSemaphoreGive(s_stat_lock);
        } else {
            raf_rb_free(&s_rb, first);
            ESP_LOGW(TAG, "failed to open %s for append", s_log_path);
        }

        xSemaphoreGive(s_file_lock);
    }

    s_task = NULL;
    vTaskDelete(NULL);
}

esp_err_t raf_logger_init(const raf_logger_cfg_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    s_file_lock = xSemaphoreCreateMutex();
    s_stat_lock = xSemaphoreCreateMutex();
    if (s_file_lock == NULL || s_stat_lock == NULL) {
        if (s_file_lock != NULL) {
            vSemaphoreDelete(s_file_lock);
            s_file_lock = NULL;
        }
        if (s_stat_lock != NULL) {
            vSemaphoreDelete(s_stat_lock);
            s_stat_lock = NULL;
        }
        return ESP_ERR_NO_MEM;
    }

    const char *base_path = NULL;
    esp_err_t err = raf_hal_storage_mount(&cfg->storage, &base_path, &s_backend);
    if (err != ESP_OK || base_path == NULL) {
        vSemaphoreDelete(s_file_lock);
        vSemaphoreDelete(s_stat_lock);
        s_file_lock = NULL;
        s_stat_lock = NULL;
        return (err != ESP_OK) ? err : ESP_FAIL;
    }

    const size_t rb_bytes = (cfg->ringbuf_bytes > 0U)
                                ? cfg->ringbuf_bytes : LOGGER_DEFAULT_RB_BYTES;
    err = raf_rb_init(&s_rb, rb_bytes);
    if (err != ESP_OK) {
        (void)raf_hal_storage_unmount();
        vSemaphoreDelete(s_file_lock);
        vSemaphoreDelete(s_stat_lock);
        s_file_lock = NULL;
        s_stat_lock = NULL;
        return err;
    }

    const char *fname = (cfg->filename != NULL && cfg->filename[0] != '\0')
                            ? cfg->filename : "data.log";
    snprintf(s_log_path, sizeof(s_log_path), "%s/%s", base_path, fname);
    snprintf(s_bak_path, sizeof(s_bak_path), "%s/%s.bak", base_path, fname);

    s_max_file_bytes = (cfg->max_file_bytes > 0U)
                           ? cfg->max_file_bytes : LOGGER_DEFAULT_MAX_BYTES;

    memset(&s_stats, 0, sizeof(s_stats));
    s_stats.active_backend = s_backend;
    s_stats.healthy = true;
    update_file_size_locked();

    s_initialized = true;
    ESP_LOGI(TAG, "init OK (backend=%s, file=%s, rb=%u B, max=%lu B)",
             raf_hal_storage_backend_name(s_backend), s_log_path,
             (unsigned)rb_bytes, (unsigned long)s_max_file_bytes);
    return ESP_OK;
}

esp_err_t raf_logger_start(void)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_running) {
        return ESP_OK;
    }

    s_running = true;
    if (xTaskCreate(logger_writer_task, "raf_logger", LOGGER_TASK_STACK, NULL,
                    2, &s_task) != pdPASS) {
        s_running = false;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t raf_logger_stop(void)
{
    if (!s_running) {
        return ESP_OK;
    }

    s_running = false;
    for (int i = 0; i < 20 && s_task != NULL; i++) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    return ESP_OK;
}

esp_err_t raf_logger_deinit(void)
{
    if (!s_initialized) {
        return ESP_OK;
    }

    (void)raf_logger_stop();
    raf_rb_deinit(&s_rb);
    (void)raf_hal_storage_unmount();

    if (s_file_lock != NULL) {
        vSemaphoreDelete(s_file_lock);
        s_file_lock = NULL;
    }
    if (s_stat_lock != NULL) {
        vSemaphoreDelete(s_stat_lock);
        s_stat_lock = NULL;
    }
    s_initialized = false;
    return ESP_OK;
}

esp_err_t raf_logger_write(const char *tag, const char *line)
{
    if (!s_initialized || !s_running || !raf_rb_is_ready(&s_rb)) {
        return ESP_ERR_INVALID_STATE;
    }
    if (line == NULL || line[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }

    const char *t = (tag != NULL && tag[0] != '\0') ? tag : "LOG";
    const unsigned long ms = (unsigned long)(raf_hal_time_us() / 1000ULL);

    char msg[LOGGER_LINE_MAX];
    int n = snprintf(msg, sizeof(msg), "[%lu][%s] %s\n", ms, t, line);
    if (n <= 0) {
        return ESP_ERR_INVALID_ARG;
    }
    size_t send_len = ((size_t)n < sizeof(msg)) ? (size_t)n : (sizeof(msg) - 1U);
    msg[send_len] = '\0';

    if (!raf_rb_send(&s_rb, msg, send_len + 1U, 0)) {
        xSemaphoreTake(s_stat_lock, portMAX_DELAY);
        s_stats.dropped++;
        xSemaphoreGive(s_stat_lock);
        return ESP_ERR_NO_MEM;
    }

    xSemaphoreTake(s_stat_lock, portMAX_DELAY);
    s_stats.queued++;
    xSemaphoreGive(s_stat_lock);
    return ESP_OK;
}

esp_err_t raf_logger_read_lines(size_t max_lines,
                                raf_logger_read_cb_t cb,
                                void *ctx,
                                size_t *out_count)
{
    if (out_count != NULL) {
        *out_count = 0;
    }
    if (!s_initialized || s_file_lock == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (cb == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    xSemaphoreTake(s_file_lock, portMAX_DELAY);

    FILE *f = fopen(s_log_path, "r");
    if (f == NULL) {
        xSemaphoreGive(s_file_lock);
        return ESP_ERR_NOT_FOUND;
    }

    char line[LOGGER_LINE_MAX];
    size_t count = 0;
    while (fgets(line, sizeof(line), f) != NULL) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }
        cb(line, ctx);
        count++;
        if (max_lines > 0U && count >= max_lines) {
            break;
        }
    }

    (void)fclose(f);
    xSemaphoreGive(s_file_lock);

    if (out_count != NULL) {
        *out_count = count;
    }
    return ESP_OK;
}

esp_err_t raf_logger_clear(void)
{
    if (!s_initialized || s_file_lock == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    xSemaphoreTake(s_file_lock, portMAX_DELAY);
    (void)remove(s_log_path);
    (void)remove(s_bak_path);
    s_stats.file_bytes = 0U;
    xSemaphoreGive(s_file_lock);

    ESP_LOGI(TAG, "log cleared (%s)", s_log_path);
    return ESP_OK;
}

raf_logger_stats_t raf_logger_get_stats(void)
{
    raf_logger_stats_t snap;
    memset(&snap, 0, sizeof(snap));
    if (!s_initialized || s_stat_lock == NULL) {
        return snap;
    }

    xSemaphoreTake(s_stat_lock, portMAX_DELAY);
    snap = s_stats;
    xSemaphoreGive(s_stat_lock);

    snap.healthy = raf_hal_storage_is_mounted() && s_running;
    snap.active_backend = raf_hal_storage_get_backend();
    (void)raf_hal_storage_get_space(&snap.total_bytes, &snap.used_bytes);
    return snap;
}

bool raf_logger_is_healthy(void)
{
    return s_initialized && s_running && raf_hal_storage_is_mounted();
}
