/*
 * raf_app.c
 *
 *  RAF App - Generic Module Registration Implementation
 *  Created on: 30 Sept 2026
 *      Author: Rafdi
 */

#include "raf_app.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG = "RAF_APP";

/* ============================================================
 * Register One Module
 * ============================================================ */
static esp_err_t raf_app_register_one(const raf_module_t *mod,
                                      raf_task_id_t *out_id)
{
    if (out_id) *out_id = RAF_TASK_INVALID_ID;

    if (mod == NULL || mod->name == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /* ---- 1. Init (optional) ---- */
    if (mod->init != NULL) {
        esp_err_t err = mod->init();
        if (err != ESP_OK) {
            if (mod->required) {
                ESP_LOGE(TAG, "[%s] init FATAL: %s",
                         mod->name, esp_err_to_name(err));
                return err;
            }
            ESP_LOGW(TAG, "[%s] init failed, skipping: %s",
                     mod->name, esp_err_to_name(err));
            return ESP_OK;
        }
        ESP_LOGI(TAG, "[%s] init OK", mod->name);
    }

    /* ---- 2. Register task (optional) ---- */
    if (mod->task.callback != NULL) {
        if (mod->task.name[0] == '\0') {
            ESP_LOGE(TAG, "[%s] task.name empty", mod->name);
            return ESP_ERR_INVALID_ARG;
        }

        raf_task_id_t id = RAF_TASK_INVALID_ID;

        esp_err_t err = raf_task_register(&mod->task, &id);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "[%s] register failed: %s",
                     mod->name, esp_err_to_name(err));
            return err;
        }

        if (out_id) *out_id = id;

        ESP_LOGI(TAG, "[%s] task '%s' registered as id=%u",
                 mod->name, mod->task.name, (unsigned)id);
    }

    return ESP_OK;
}

/* ============================================================
 * Public API
 * ============================================================ */
esp_err_t raf_app_register_modules_ex(const raf_module_t *modules, size_t count,
                                      raf_task_id_t *ids_out,
                                      size_t ids_capacity,
                                      size_t *registered_out)
{
    if (registered_out) *registered_out = 0;

    if (modules == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (ids_out != NULL && ids_capacity < count) {
        ESP_LOGE(TAG, "ids_capacity (%zu) < count (%zu)", ids_capacity, count);
        return ESP_ERR_INVALID_ARG;
    }
    if (count == 0) {
        ESP_LOGW(TAG, "No modules to register");
        return ESP_OK;
    }

    ESP_LOGI(TAG, "Registering %zu module(s)...", count);

    for (size_t i = 0; i < count; i++) {
        raf_task_id_t id = RAF_TASK_INVALID_ID;

        esp_err_t err = raf_app_register_one(&modules[i], &id);

        if (ids_out != NULL) {
            ids_out[i] = id;
        }

        if (err != ESP_OK) {
            if (modules[i].required) {
                ESP_LOGE(TAG, "Module '%s' required, aborting",
                         modules[i].name);
                return err;
            }
            /* Optional module failed - continue */
        }

        if (registered_out) (*registered_out)++;
    }

    ESP_LOGI(TAG, "All modules processed");
    return ESP_OK;
}

esp_err_t raf_app_register_modules(const raf_module_t *modules, size_t count)
{
    return raf_app_register_modules_ex(modules, count, NULL, 0, NULL);
}
