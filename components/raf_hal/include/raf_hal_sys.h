/*
 * raf_hal_sys.h
 *
 *  RAF HAL - System Time, Delay, Heap, and Reset Abstraction
 *  Created on: 16 Dec 2026
 *      Author: Rafdi
 */

#ifndef RAF_HAL_SYS_H_
#define RAF_HAL_SYS_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

uint64_t raf_hal_time_us(void);
void     raf_hal_delay_us(uint32_t us);
void     raf_hal_delay_ms(uint32_t ms);
uint32_t raf_hal_free_heap_bytes(void);
void     raf_hal_reboot(void);

#ifdef __cplusplus
}
#endif

#endif /* RAF_HAL_SYS_H_ */
