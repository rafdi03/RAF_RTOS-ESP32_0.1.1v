/*
 * test_skeleton.c
 *
 *  RAF Framework - User Module Unit Test Template (Hardware-Free)
 *
 *  Pattern:
 *    - Decouple hardware reads via callback injection (sensor_read_fn).
 *    - When RAF_TEST_ENV is defined, use a mock data array to test
 *      threshold logic, filtering, and formatting without a physical sensor.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "esp_err.h"
#include "esp_log.h"
#include "esp_system.h"

static const char *TAG = "TEST_SKEL";

typedef esp_err_t (*user_sensor_read_fn)(float *out_val);

static user_sensor_read_fn s_read_fn = NULL;

#ifdef RAF_TEST_ENV
static const float s_mock_samples[] = { 1.0f, 1.2f, 2.8f, 0.9f };
static size_t      s_mock_idx = 0;

static esp_err_t mock_sensor_read(float *out_val)
{
    if (out_val == NULL) return ESP_ERR_INVALID_ARG;
    *out_val = s_mock_samples[s_mock_idx % 4];
    s_mock_idx++;
    return ESP_OK;
}
#endif

esp_err_t user_module_test_init(user_sensor_read_fn hw_read_fn)
{
#ifdef RAF_TEST_ENV
    (void)hw_read_fn;
    s_read_fn = mock_sensor_read;
#else
    s_read_fn = hw_read_fn;
#endif
    return (s_read_fn != NULL) ? ESP_OK : ESP_ERR_INVALID_ARG;
}

bool user_module_run_once(float alert_threshold, bool *out_alert)
{
    if (s_read_fn == NULL || out_alert == NULL) {
        return false;
    }
    float val = 0.0f;
    if (s_read_fn(&val) != ESP_OK) {
        return false;
    }
    *out_alert = (val > alert_threshold);
    return true;
}

void user_module_verify_self(void)
{
    const uint32_t heap_before = esp_get_free_heap_size();
    bool alert = false;

    ESP_LOGI(TAG, "Starting module verification (heap=%lu)", (unsigned long)heap_before);
    for (int i = 0; i < 4; i++) {
        (void)user_module_run_once(2.5f, &alert);
        ESP_LOGI(TAG, "sample %d -> alert=%d", i, alert ? 1 : 0);
    }

    const uint32_t heap_after = esp_get_free_heap_size();
    ESP_LOGI(TAG, "Done (heap=%lu, delta=%ld)",
             (unsigned long)heap_after,
             (long)((int32_t)heap_after - (int32_t)heap_before));
}
