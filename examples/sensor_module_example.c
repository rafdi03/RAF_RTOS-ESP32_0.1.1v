/*
 * sensor_module_example.c
 *
 * Template modul RAF. File ini TIDAK ikut dibuild (hanya referensi).
 * Copy isi file ini ke component kamu sendiri, lalu daftarkan modulnya
 * di main.c.
 *
 * Pola yang dipakai:
 *   - init()      : inisialisasi hardware, sekali, sebelum task dibuat
 *   - task()      : dipanggil tiap period_ms oleh scheduler
 *   - stats       : dibaca dari task lain / HTTP / console
 */

#include "raf_core.h"
#include "raf_app.h"
#include "raf_utils.h"
#include "esp_log.h"

static const char *TAG = "SENSOR";

/* ============================================================
 * State modul (static: tidak ada global yang bocor ke luar)
 * ============================================================ */
static raf_kalman1d_t s_kalman;
static raf_task_id_t  s_self_id = RAF_TASK_INVALID_ID;

/* ============================================================
 * Init — dipanggil sekali oleh raf_app_register_modules()
 * ============================================================ */
static esp_err_t sensor_init(void)
{
    /* Contoh: init bus I2C/SPI/ADC di sini.
     * Jangan buat task di sini — scheduler yang membuatnya. */

    raf_kalman1d_init(&s_kalman, /*Q=*/0.01f, /*R=*/0.5f, /*x0=*/0.0f);

    ESP_LOGI(TAG, "sensor init OK");
    return ESP_OK;
}

/* ============================================================
 * Baca hardware — pisahkan dari callback supaya mudah di-unit-test
 * ============================================================ */
static float sensor_read_raw(void)
{
    /* Ganti dengan pembacaan nyata (ADC, I2C, dsb). */
    return 25.0f;
}

/* ============================================================
 * Task callback — dipanggil scheduler tiap period_ms
 * ============================================================ */
static void sensor_task(void *arg)
{
    (void)arg;

    float raw    = sensor_read_raw();
    float smooth = raf_kalman1d_update(&s_kalman, raw);

    /* Kirim ke modul lain lewat ring buffer (non-blocking).
     * Penerima wajib memanggil raf_ringbuf_free() setelah receive. */
    float payload[2] = { raw, smooth };
    if (!raf_ringbuf_send(payload, sizeof(payload), 0)) {
        /* Buffer penuh: jangan block di dalam callback. Cukup catat. */
        ESP_LOGW(TAG, "ringbuf penuh, sample dibuang");
    }
}

/* ============================================================
 * Contoh pembacaan statistik dari modul lain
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
 * Deskripsi modul — daftarkan di main.c
 * ============================================================ */
const raf_module_t sensor_module = {
    .name     = "sensor",
    .required = true,              /* init gagal = boot gagal, ketahuan cepat */
    .init     = sensor_init,
    .task = {
        .name            = "sensor",   /* maks 15 karakter */
        .period_ms       = 500,
        .phase_ms        = 100,        /* stagger: jangan semua start bersamaan */
        .deadline_ms     = 300,        /* harus <= period_ms */
        .priority        = RAF_PRIO_MID,
        .core            = RAF_CORE_ANY,
        .stack_size      = 4096,
        .callback        = sensor_task,
        .arg             = NULL,
        .enabled_on_boot = true,
    },
};

/* Di main.c:

   extern const raf_module_t sensor_module;
   static const raf_module_t *s_modules[] = { &sensor_module };
   ...
   ESP_ERROR_CHECK(raf_app_register_modules(s_modules, 1));

   Atau, karena raf_app memakai array of struct (bukan pointer), cukup
   salin literal di atas ke dalam array s_modules di main.c.
*/
