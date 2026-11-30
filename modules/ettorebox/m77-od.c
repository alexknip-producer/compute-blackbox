// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "volume.h"
#include "dsp.h"

typedef struct {
    px_hb os_a[4];
    px_bq drv_hp;
    px_bq drv_shelf;
    px_bq drv_t1;
    float drv_gain;
    float drv_level;
    float drv_blend;
    float drv_bias;
    float drv_off;
    float drv_dcs;
    float drv_shelf_lo;
    uint8_t initialized, last[3];
    LlfxVolume volume;
} px_engine;

#include "halfband.h"

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float dr = f01(q[0]);
    e->drv_gain = db2lin(39.88f + (67.88f - 39.88f) * dr);
    bq_hp1(&e->drv_hp, sr, 10.0f);
    bq_hp1(&e->drv_shelf, sr, 1111.0f);
    e->drv_shelf_lo = 1.f / e->drv_gain;
    bq_lowpass(&e->drv_t1, 192000.f, 1249.0f * eb_powf(4995.0f / 1249.0f, f01(q[1])), .7f);
    e->drv_level = 0.071f * db2lin(-11.89f);
    e->drv_bias = 0.06363f * .01f;
    e->drv_off = px_tanh(e->drv_bias);
    e->drv_blend = 0.09043f * .01f * (1.f - .8f * dr);
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    x = bq_run(&e->drv_hp, x);
    x = x * e->drv_shelf_lo + bq_run(&e->drv_shelf, x);
    float u[4];
    up4(e->os_a, x, u);
    for (int j = 0; j < 4; ++j) {
        float d = u[j] * e->drv_gain;
        d = px_tanh(d + e->drv_bias) - e->drv_off;
        e->drv_dcs += (d - e->drv_dcs) * (6.2831853f * 12.f / 192000.f);
        d -= e->drv_dcs;
        d = bq_run(&e->drv_t1, d);
        u[j] = d * e->drv_level + u[j] * e->drv_blend;
    }
    x = down4(e->os_a, u);
    return x;
}

#define OUTPUT_VOLUME 2
#define CONTROL_COUNT 3
#define OUTPUT_GAIN 1.0000000000f
#include "process.h"
