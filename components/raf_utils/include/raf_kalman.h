/*
 * raf_kalman.h
 *
 *  RAF Utils - Kalman Filter 1D (skalar)
 *  Created on: 23 Sept 2026
 *      Author: Rafdi
 *
 *  Cocok untuk smoothing sensor skalar (suhu, pH, jarak, arus).
 *  Model: state = nilai, process noise Q, measurement noise R.
 */

#ifndef RAF_UTILS_RAF_KALMAN_H_
#define RAF_UTILS_RAF_KALMAN_H_

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float Q;           /* process noise                          */
    float R;           /* measurement noise (dipaksa >= 1e-6)    */
    float P;           /* estimasi covariance                    */
    float x;           /* nilai terfilter                        */
    bool  initialized; /* false = update pertama langsung pakai z */
} raf_kalman1d_t;

/**
 * @brief Inisialisasi filter.
 *
 * @param kf  Instance filter.
 * @param Q   Process noise (>= 0). Semakin besar = semakin responsif.
 * @param R   Measurement noise (> 0). Semakin besar = semakin halus.
 * @param x0  Nilai awal.
 */
void  raf_kalman1d_init(raf_kalman1d_t *kf, float Q, float R, float x0);

/**
 * @brief Reset filter.
 *
 * `initialized = false`, `P = 1`. Nilai `x` dipertahankan sampai
 * update berikutnya.
 */
void  raf_kalman1d_reset(raf_kalman1d_t *kf);

/**
 * @brief Masukkan measurement, kembalikan nilai terfilter.
 *
 * Update: P += Q; K = P/(P+R); x += K*(z-x); P = (1-K)*P.
 */
float raf_kalman1d_update(raf_kalman1d_t *kf, float measurement);

#ifdef __cplusplus
}
#endif

#endif /* RAF_UTILS_RAF_KALMAN_H_ */
