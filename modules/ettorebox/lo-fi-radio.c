// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float sfx_c;
    float sfx_mix;
    px_bq sfx_f1;
    px_bq sfx_f2;
    uint8_t initialized, last[3];
} px_engine;

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    bq_highpass(&e->sfx_f1, sr, 350.0f + f01(q[0]) * 250.0f, 0.7f);
    bq_lowpass(&e->sfx_f2, sr, 1500.0f + f01(q[0]) * 2500.0f, 1.4f);
    e->sfx_c = 1.0f + f01(q[1]) * 8.0f;
    e->sfx_mix = f01(q[2]);
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    float y = bq_run(&e->sfx_f2, bq_run(&e->sfx_f1, x));
    y = px_tanh(y * e->sfx_c) * (1.5f / (1.0f + e->sfx_c * 0.2f));
    x = x + (y - x) * e->sfx_mix;
    return x;
}

#define CONTROL_COUNT 3
#define OUTPUT_GAIN 0.8679605773f
#define DRY_SIDE_GAIN (1.f - e->sfx_mix)
#include "process.h"
