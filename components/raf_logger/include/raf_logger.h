/*
 * raf_logger.h
 *
 *  RAF Logger - Non-Blocking Modular Data Logger (Flash / SD Card)
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 *
 *  Layer 3 Service:
 *    - Producers call raf_logger_write() in a non-blocking manner (queued into raf_rb_t).
 *    - A separate writer task writes to storage and performs automatic log rotation.
 *    - Log reads (raf_logger_read_lines) are protected by a mutex so they are safe
 *      when executed concurrently with writes or WiFi/MQTT/UART/CAN.
 */

#ifndef RAF_LOGGER_H_
#define RAF_LOGGER_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include "raf_hal_storage.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    raf_hal_storage_cfg_t storage;
    const char           *filename;       /* default "data.log" */
    size_t                ringbuf_bytes;  /* default 4096 */
    uint32_t              max_file_bytes; /* default 131072 (128 KB) */
} raf_logger_cfg_t;

typedef struct {
    bool                      healthy;
    raf_hal_storage_backend_t active_backend;
    uint32_t                  queued;
    uint32_t                  written;
    uint32_t                  dropped;
    uint32_t                  rotations;
    uint32_t                  file_bytes;
    uint64_t                  total_bytes;
    uint64_t                  used_bytes;
} raf_logger_stats_t;

typedef void (*raf_logger_read_cb_t)(const char *line, void *ctx);

esp_err_t          raf_logger_init(const raf_logger_cfg_t *cfg);
esp_err_t          raf_logger_start(void);
esp_err_t          raf_logger_stop(void);
esp_err_t          raf_logger_deinit(void);

esp_err_t          raf_logger_write(const char *tag, const char *line);
esp_err_t          raf_logger_read_lines(size_t max_lines,
                                         raf_logger_read_cb_t cb,
                                         void *ctx,
                                         size_t *out_count);
esp_err_t          raf_logger_clear(void);
raf_logger_stats_t raf_logger_get_stats(void);
bool               raf_logger_is_healthy(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_LOGGER_H_ */
