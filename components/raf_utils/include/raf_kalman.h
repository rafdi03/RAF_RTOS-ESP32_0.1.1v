/*
 * raf_kalman.h
 *
 *  RAF Utils - 1D (Scalar) Kalman Filter
 *  Created on: 23 Sept 2026
 *      Author: Rafdi
 *
 *  Suitable for smoothing scalar sensors (temperature, pH, distance, current).
 *  Model: state = value, process noise Q, measurement noise R.
 */

#ifndef RAF_UTILS_RAF_KALMAN_H_
#define RAF_UTILS_RAF_KALMAN_H_

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float Q;           /* process noise                            */
    float R;           /* measurement noise (clamped >= 1e-6)      */
    float P;           /* covariance estimate                      */
    float x;           /* filtered value                           */
    bool  initialized; /* false = first update uses z directly     */
} raf_kalman1d_t;

/**
 * @brief Initialize the filter.
 *
 * @param kf  Filter instance.
 * @param Q   Process noise (>= 0). Larger = more responsive.
 * @param R   Measurement noise (> 0). Larger = smoother.
 * @param x0  Initial value.
 */
void  raf_kalman1d_init(raf_kalman1d_t *kf, float Q, float R, float x0);

/**
 * @brief Reset the filter.
 *
 * `initialized = false`, `P = 1`. Value `x` is preserved until
 * the next update.
 */
void  raf_kalman1d_reset(raf_kalman1d_t *kf);

/**
 * @brief Feed a measurement and return the filtered value.
 *
 * Update: P += Q; K = P/(P+R); x += K*(z-x); P = (1-K)*P.
 */
float raf_kalman1d_update(raf_kalman1d_t *kf, float measurement);

#ifdef __cplusplus
}
#endif

#endif /* RAF_UTILS_RAF_KALMAN_H_ */
