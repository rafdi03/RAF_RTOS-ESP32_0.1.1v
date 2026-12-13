/*
 * raf_config.h
 *
 *  RAF Framework — Konfigurasi Compile-Time
 *  Created on: 19 Sept 2026
 *      Author: Rafdi
 *
 *  Semua konfigurasi framework terpusat di file ini.
 *  User bisa override dengan 2 cara:
 *
 *   1. Edit nilai langsung di bawah (paling mudah).
 *   2. Override via build flag:
 *        idf.py -DRAF_CONFIG_MAX_TASKS=16 build
 *
 *      Atau di CMakeLists.txt:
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
 * @brief Jumlah maksimum task yang bisa didaftarkan.
 *
 * Setiap task memakan: ~150 byte RAM (slot struct) + stack_size.
 * 16 task x 3072 byte = ~50 KB RAM. Pastikan heap cukup sebelum
 * menaikkan nilai ini.
 *
 * Range valid: 1 - 64.
 */
#ifndef RAF_CONFIG_MAX_TASKS
#define RAF_CONFIG_MAX_TASKS 32
#endif

/**
 * @brief Panjang maksimum nama task (termasuk null terminator).
 *
 * Range valid: 8 - 64.
 */
#ifndef RAF_CONFIG_TASK_NAME_MAX_LEN
#define RAF_CONFIG_TASK_NAME_MAX_LEN 16
#endif

/**
 * @brief Ukuran stack default per task (byte).
 *
 * Dipakai jika `raf_task_config_t.stack_size == 0`.
 * 3072 byte cukup untuk task ringan (logging, sensor polling,
 * queue/ring buffer). Task yang memakai printf besar, TLS, atau
 * JSON parsing sebaiknya 4096 - 8192.
 *
 * Range valid: 2048 - 16384.
 */
#ifndef RAF_CONFIG_DEFAULT_STACK_SIZE
#define RAF_CONFIG_DEFAULT_STACK_SIZE 3072
#endif

/* ============================================================
 * WATCHDOG CONFIGURATION
 * ============================================================ */

/**
 * @brief Aktifkan task watchdog (1 = aktif, 0 = nonaktif).
 *
 * Recommended: 1.
 * Nonaktifkan hanya untuk debugging atau jika ada task yang
 * memang tidak boleh di-reset oleh WDT (rare).
 */
#ifndef RAF_CONFIG_WDT_ENABLED
#define RAF_CONFIG_WDT_ENABLED 1
#endif

/**
 * @brief WDT timeout default (ms).
 *
 * Nilai ini menjadi MINIMUM. Jika auto-expand aktif (lihat bawah)
 * dan ada task dengan period lebih lama, WDT akan otomatis
 * diperpanjang.
 *
 * Range aman: 1000 - 30000 ms.
 */
#ifndef RAF_CONFIG_WDT_TIMEOUT_MS
#define RAF_CONFIG_WDT_TIMEOUT_MS 12000
#endif

/**
 * @brief Auto-expand WDT jika ada task dengan period panjang.
 *
 * Jika 1 (default):
 *   WDT timeout = MAX(RAF_CONFIG_WDT_TIMEOUT_MS, max_period + grace)
 *
 * Jika 0:
 *   WDT timeout = RAF_CONFIG_WDT_TIMEOUT_MS (fixed)
 *   User bertanggung jawab jika ada task dengan period > timeout.
 *   Framework akan log warning jika mendeteksi hal ini.
 */
#ifndef RAF_CONFIG_WDT_AUTO_EXPAND
#define RAF_CONFIG_WDT_AUTO_EXPAND 1
#endif

/**
 * @brief Grace margin untuk auto-expand (ms).
 *
 * WDT timeout = max_period + margin saat auto-expand aktif.
 * Margin harus cukup untuk satu iterasi task yang paling lambat.
 */
#ifndef RAF_CONFIG_WDT_GRACE_MARGIN_MS
#define RAF_CONFIG_WDT_GRACE_MARGIN_MS 3000
#endif

/**
 * @brief Perilaku saat timeout WDT (1 = panic/reboot, 0 = hanya warning).
 *
 * Framework meng-override setelan `CONFIG_ESP_TASK_WDT_PANIC` di sdkconfig
 * saat `raf_init()` berjalan. Set 0 bila saat development ingin device
 * tetap hidup walau ada task yang macet.
 */
#ifndef RAF_CONFIG_WDT_TRIGGER_PANIC
#define RAF_CONFIG_WDT_TRIGGER_PANIC 1
#endif

/**
 * @brief Bitmask core yang idle task-nya ikut diawasi WDT.
 *
 * 0        = idle task tidak diawasi (default; aman untuk task
 *            prioritas tinggi yang menyita CPU).
 * 0x1 / 0x2 / 0x3 = idle task core 0 / core 1 / keduanya diawasi.
 *
 * Framework meng-override `CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPUx`.
 */
#ifndef RAF_CONFIG_WDT_IDLE_CORE_MASK
#define RAF_CONFIG_WDT_IDLE_CORE_MASK 0
#endif

/* ============================================================
 * COMPILE-TIME VALIDATION
 * ============================================================ */

#if RAF_CONFIG_MAX_TASKS < 1 || RAF_CONFIG_MAX_TASKS > 64
#error "RAF_CONFIG_MAX_TASKS harus antara 1 dan 64"
#endif

#if RAF_CONFIG_TASK_NAME_MAX_LEN < 8 || RAF_CONFIG_TASK_NAME_MAX_LEN > 64
#error "RAF_CONFIG_TASK_NAME_MAX_LEN harus antara 8 dan 64"
#endif

#if RAF_CONFIG_DEFAULT_STACK_SIZE < 2048 || RAF_CONFIG_DEFAULT_STACK_SIZE > 16384
#error "RAF_CONFIG_DEFAULT_STACK_SIZE harus antara 2048 dan 16384 byte"
#endif

#if RAF_CONFIG_WDT_TIMEOUT_MS < 100
#error "RAF_CONFIG_WDT_TIMEOUT_MS minimal 100 ms"
#endif

#if RAF_CONFIG_WDT_GRACE_MARGIN_MS < 100
#error "RAF_CONFIG_WDT_GRACE_MARGIN_MS minimal 100 ms"
#endif

#if RAF_CONFIG_WDT_IDLE_CORE_MASK < 0 || RAF_CONFIG_WDT_IDLE_CORE_MASK > 3
#error "RAF_CONFIG_WDT_IDLE_CORE_MASK harus 0..3"
#endif

#endif /* RAF_CORE_RAF_CONFIG_H_ */
