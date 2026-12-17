/*
 * raf_kalman.c
 *
 *  RAF Utils - Kalman Filter 1D
 *  Created on: 23 Sept 2026
 *      Author: Rafdi
 */

#include "raf_kalman.h"
#include <stddef.h>

#define RAF_KALMAN_R_MIN  1e-6f

void raf_kalman1d_init(raf_kalman1d_t *kf, float Q, float R, float x0)
{
    if (kf == NULL) return;

    kf->Q = (Q > 0.0f) ? Q : 0.0f;
    kf->R = (R > RAF_KALMAN_R_MIN) ? R : RAF_KALMAN_R_MIN;

    kf->P           = 1.0f;
    kf->x           = x0;
    kf->initialized = true;
}

void raf_kalman1d_reset(raf_kalman1d_t *kf)
{
    if (kf == NULL) return;

    kf->P           = 1.0f;
    kf->initialized = false;
}

float raf_kalman1d_update(raf_kalman1d_t *kf, float measurement)
{
    if (kf == NULL) return measurement;

    /* Safeguard in case the struct was populated manually without init() */
    if (!(kf->R > RAF_KALMAN_R_MIN)) {
        kf->R = RAF_KALMAN_R_MIN;
    }

    if (!kf->initialized) {
        kf->x           = measurement;
        kf->P           = 1.0f;
        kf->initialized = true;
        return measurement;
    }

    kf->P = kf->P + kf->Q;
    float K = kf->P / (kf->P + kf->R);
    kf->x   = kf->x + K * (measurement - kf->x);
    kf->P   = (1.0f - K) * kf->P;

    return kf->x;
}
