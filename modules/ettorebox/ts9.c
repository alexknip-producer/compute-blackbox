// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    px_hb os_a[4];
    px_bq drv_hp;
    px_bq drv_shelf;
    px_bq drv_t1;
    float drv_gain;
    float drv_level;
    float drv_shelf_lo;
    uint8_t initialized, last[3];
} px_engine;

#include "halfband.h"

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float dr = f01(q[0]), level = f01(q[2]);
    e->drv_gain = db2lin(29.46f + (49.46f - 29.46f) * dr);
    bq_hp1(&e->drv_hp, sr, 69.84f);
    bq_hp1(&e->drv_shelf, sr, 100.0f);
    e->drv_shelf_lo = 1.f / e->drv_gain;
    bq_lowpass(&e->drv_t1, 192000.f, 2102.0f * eb_powf(1.132e+04f / 2102.0f, f01(q[1])), .7f);
    e->drv_level = 0.064f * 2.f * level * db2lin(-9.03f);
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    x = bq_run(&e->drv_hp, x);
    x = x * e->drv_shelf_lo + bq_run(&e->drv_shelf, x);
    float u[4];
    up4(e->os_a, x, u);
    for (int j = 0; j < 4; ++j) {
        float d = u[j] * e->drv_gain;
        d = px_tanh(d);
        d = bq_run(&e->drv_t1, d);
        u[j] = d * e->drv_level;
    }
    x = down4(e->os_a, u);
    return x;
}

#define CONTROL_COUNT 3
#define OUTPUT_GAIN 1.0000000000f
#include "process.h"
