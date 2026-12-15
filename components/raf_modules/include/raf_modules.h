/*
 * raf_modules.h
 *
 *  RAF Modules - Adaptive Umbrella Header
 *  Created on: 15 Dec 2026
 *      Author: Rafdi
 *
 *  Setiap modul di-include secara kondisional via __has_include agar
 *  penghapusan modul tertentu tidak menimbulkan error kompilasi.
 */

#ifndef RAF_MODULES_H_
#define RAF_MODULES_H_

#if __has_include("raf_mod_relay.h")
#define RAF_HAS_MOD_RELAY 1
#include "raf_mod_relay.h"
#else
#define RAF_HAS_MOD_RELAY 0
#endif

#if __has_include("raf_mod_imu.h")
#define RAF_HAS_MOD_IMU 1
#include "raf_mod_imu.h"
#else
#define RAF_HAS_MOD_IMU 0
#endif

#if __has_include("raf_mod_lcd.h")
#define RAF_HAS_MOD_LCD 1
#include "raf_mod_lcd.h"
#else
#define RAF_HAS_MOD_LCD 0
#endif

#endif /* RAF_MODULES_H_ */
