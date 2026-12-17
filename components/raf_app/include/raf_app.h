/*
 * raf_app.h
 *
 *  RAF App - Generic Module Registration
 *  Created on: 30 Sept 2026
 *      Author: Rafdi
 *
 *  API untuk mendaftarkan kumpulan modul aplikasi ke scheduler
 *  dalam satu panggilan. Generic - tidak tahu apa itu sensor,
 *  DHT22, LCD, dll.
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
 * @brief Deskripsi satu modul aplikasi.
 *
 * Modul adalah kumpulan dari:
 *   - init function (opsional)
 *   - task configuration (opsional)
 *
 * Jika `required = true` dan init gagal, seluruh proses register
 * dibatalkan. Jika `required = false`, modul dilewati dengan warning
 * (task-nya juga tidak didaftarkan).
 *
 * Urutan elemen di array = urutan init = urutan task ID.
 */
typedef struct raf_module_s {
	const char *name;		 /* Nama modul (untuk logging)       */
	esp_err_t (*init)(void); /* Opsional - dipanggil sekali      */
	raf_task_config_t task;	 /* callback NULL = tidak ada task   */
	bool required;			 /* true = fatal jika init gagal     */
} raf_module_t;

/* ============================================================
 * API
 * ============================================================ */

/**
 * @brief Register kumpulan modul ke scheduler (tanpa output ID).
 *
 * STABILITY: STABLE (v1.x). Perubahan breaking hanya di v2.0.
 *
 * Untuk setiap modul:
 *   1. Jika `init != NULL`, panggil init()
 *   2. Jika `task.callback != NULL`, daftarkan task
 *
 * @param modules  Array modul (tidak boleh NULL)
 * @param count    Jumlah elemen
 *
 * @return ESP_OK jika semua modul required berhasil
 */
esp_err_t raf_app_register_modules(const raf_module_t *modules, size_t count);

/**
 * @brief Sama seperti di atas, tapi mengembalikan task ID per modul.
 *
 * @param modules       Array modul
 * @param count         Jumlah elemen
 * @param ids_out       Opsional; array penerima task ID (boleh NULL)
 * @param ids_capacity  Kapasitas `ids_out`
 * @param registered_out Opsional; jumlah modul yang berhasil diproses
 *
 * Modul yang tidak punya task (callback NULL) atau yang dilewati karena
 * init gagal akan diisi `RAF_TASK_INVALID_ID`.
 *
 * @return ESP_OK bila semua modul required berhasil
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
