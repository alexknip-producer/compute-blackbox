// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    px_hb os_a[4];
    px_bq drv_hp;
    px_bq drv_mid;
    px_bq drv_t1;
    float drv_gain;
    float drv_level;
    float drv_bias;
    float drv_off;
    float drv_dcs;
    uint8_t initialized, last[3];
} px_engine;

#include "halfband.h"

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float dr = f01(q[0]), level = f01(q[2]);
    e->drv_gain = db2lin(12.0f + (36.0f - 12.0f) * dr);
    bq_hp1(&e->drv_hp, sr, (q[1] < 34 ? 90.f : q[1] < 67 ? 450.f : 1600.f));
    bq_peak(&e->drv_mid, sr, 2600.f, 0.8f, 2.5f);
    bq_lowpass(&e->drv_t1, 192000.f, 6500.0f * eb_powf(6500.0f / 6500.0f, f01(q[1])), .7f);
    e->drv_level = 2.f * level * db2lin(q[1] < 34 ? -23.36f : q[1] < 67 ? -21.81f : -20.19f);
    e->drv_bias = 30.0f * .01f;
    e->drv_off = px_tanh(e->drv_bias);
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    x = bq_run(&e->drv_hp, x);
    x = bq_run(&e->drv_mid, x);
    float u[4];
    up4(e->os_a, x, u);
    for (int j = 0; j < 4; ++j) {
        float d = u[j] * e->drv_gain;
        d = px_tanh(d + e->drv_bias) - e->drv_off;
        e->drv_dcs += (d - e->drv_dcs) * (6.2831853f * 12.f / 192000.f);
        d -= e->drv_dcs;
        d = bq_run(&e->drv_t1, d);
        u[j] = d * e->drv_level;
    }
    x = down4(e->os_a, u);
    return x;
}

#define CONTROL_COUNT 3
#define OUTPUT_GAIN 1.0000000000f
#include "process.h"
