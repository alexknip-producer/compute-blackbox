// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    px_hb os_a[4];
    px_bq drv_hp;
    px_bq drv_t1;
    px_bq drv_t2;
    float drv_gain;
    float drv_level;
    uint8_t initialized, last[4];
} px_engine;

#include "halfband.h"

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float dr = f01(q[0]), level = f01(q[3]);
    e->drv_gain = db2lin(36.83f + (61.83f - 36.83f) * dr);
    bq_hp1(&e->drv_hp, sr, 49.27f);
    bq_peak(&e->drv_t1, 192000.f, 100.1f, .9f, f01(q[1]) * 15.f);
    bq_peak(&e->drv_t2, 192000.f, 1265.0f, .7f, f01(q[2]) * 15.f);
    e->drv_level = 0.032f * 2.f * level * db2lin(-12.62f);
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    x = bq_run(&e->drv_hp, x);
    float u[4];
    up4(e->os_a, x, u);
    for (int j = 0; j < 4; ++j) {
        float d = u[j] * e->drv_gain;
        float a = px_abs(d);
        float y = a < .7f ? a : 1.f - .09f / (a - .4f);
        d = d < 0.f ? -y : y;
        d = bq_run(&e->drv_t1, d);
        d = bq_run(&e->drv_t2, d);
        u[j] = d * e->drv_level;
    }
    x = down4(e->os_a, u);
    return x;
}

#define CONTROL_COUNT 4
#define OUTPUT_GAIN 1.0000000000f
#include "process.h"
