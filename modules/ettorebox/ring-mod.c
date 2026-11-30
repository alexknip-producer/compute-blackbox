// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float sfx_ph;
    float sfx_ph2;
    float sfx_inc;
    float sfx_c;
    float sfx_d;
    float sfx_mix;
    uint8_t initialized, last[3];
} px_engine;

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    e->sfx_inc = 20.0f * eb_powf(100.0f, f01(q[0])) / sr;
    e->sfx_mix = f01(q[1]);
    e->sfx_c = f01(q[2]) * 0.5f;
    e->sfx_d = 1.3f / sr;
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    e->sfx_ph2 = wrap1(e->sfx_ph2 + e->sfx_d);
    e->sfx_ph = wrap1(e->sfx_ph + e->sfx_inc * (1.0f + e->sfx_c * lfo_sin(e->sfx_ph2)));
    float c = sin_hq(e->sfx_ph);
    x = x * (1.0f - e->sfx_mix) + x * c * e->sfx_mix * 1.4f;
    return x;
}

#define CONTROL_COUNT 3
#define OUTPUT_GAIN 1.5523870100f
#define DRY_SIDE_GAIN (1.f - e->sfx_mix)
#include "process.h"
