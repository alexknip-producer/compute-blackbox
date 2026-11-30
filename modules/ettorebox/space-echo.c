// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#define CONTROL_COUNT 5
#include "delay.h"

INLINE void configure(px_engine *e, const uint8_t *q)
{
    float len = dly_ms(q[0]) * 0.001f * 24000.f;
    if (len > (float)(DELAY_TICKS - 500)) len = (float)(DELAY_TICKS - 500);
    if (!e->initialized) e->dly_len = len;
    e->dly_tgt = len;
    e->dly_fb = f01(q[1]) * 0.95f;
    e->dly_satn = 1.0f;
    e->dly_mix = f01(q[2]);
    e->dly_wow = 0.0f;
    e->dly_flut = 0.0f;
    e->dly_sat = 0.0f;
    e->dly_q = 0.0f;
    e->dly_mod = 0.0f;
    e->dly_inc = 0.7f / 24000.f;
    e->dly_inc2 = 8.0f / 24000.f;
    float tone = f01(q[3]);

    int h = ((0x7563421u >> (4 * (int)(tone * 6.99f))) & 15), nh = (h & 1) + ((h >> 1) & 1) + ((h >> 2) & 1);
    e->dly_heads = h;
    e->dly_hn = 1.0f / eb_sqrtf((float)nh);
    e->dly_hf = 1.0f / (float)nh;
    bq_lowpass(&e->dly_lp, 24000.f, 4500.0f, 0.7f);
    bq_highpass(&e->dly_hp, 24000.f, 150.0f, 0.7f);
    e->dly_sat = 2.0f;
    e->dly_wow = 0.5f + f01(q[4]) * (len * 0.003f + 2.5f);
    e->dly_flut = f01(q[4]) * 1.25f;

    if (e->dly_flut == 0.0f) e->dly_inc2 = 0.0f;
    if (e->dly_sat > 0.0f) {
        e->dly_sat = 1.0f + e->dly_sat * 0.5f;
        e->dly_satn = 1.0f / e->dly_sat;
        float f = f01(q[1]);
        e->dly_fb = f < 0.85f ? f * 0.95f : 0.8075f + (f - 0.85f) * 1.817f;
    }
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    float wet = delay_sample(e, x, SPACE_HEADS, 1, 1, 0, 1);
    *side = delay_side(&e->side, wet);
    return wet;
}

#define OUTPUT_GAIN 1.f
#include "delay-reset.h"
