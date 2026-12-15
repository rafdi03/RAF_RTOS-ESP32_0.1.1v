/*
 * hello_module.c
 *
 *  RAF Framework - Contoh Minimal (< 5 Menit Jalan)
 *
 *  Cara pakai:
 *    1. Salin fungsi hello_init / hello_task dan entri s_hello_module ke main.c.
 *    2. Set APP_WIFI_SSID & APP_WIFI_PASSWORD di main/app_config.h.
 *    3. Jalankan: .\build.ps1 -p COMx flash monitor
 */

#include <stdio.h>

#include "esp_log.h"
#include "raf_app.h"
#include "raf_com.h"
#include "raf_core.h"

static const char *TAG = "HELLO_MOD";
static uint32_t    s_counter = 0;

static esp_err_t hello_init(void)
{
    s_counter = 0;
    ESP_LOGI(TAG, "hello_module siap");
    return ESP_OK;
}

static void hello_task(void *arg)
{
    (void)arg;
    s_counter++;

    char payload[64];
    snprintf(payload, sizeof(payload), "{\"hello\":%lu}", (unsigned long)s_counter);

    /* Non-blocking: kirim ke MQTT, atau masuk offline buffer bila belum online */
    (void)raf_com_publish("device/hello/ping", payload, 0);
    ESP_LOGI(TAG, "ping #%lu", (unsigned long)s_counter);
}

/* Contoh deskriptor modul untuk dimasukkan ke tabel s_modules[] di main.c */
const raf_module_t g_hello_module = {
    .name     = "hello",
    .required = true,
    .init     = hello_init,
    .task = {
        .name            = "hello",
        .period_ms       = 2000,
        .phase_ms        = 100,
        .deadline_ms     = 200,
        .priority        = RAF_PRIO_MID,
        .core            = RAF_CORE_ANY,
        .stack_size      = 3072,
        .callback        = hello_task,
        .enabled_on_boot = true,
    },
};
