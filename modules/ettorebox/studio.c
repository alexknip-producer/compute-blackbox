// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float cmp_env;
    float cmp_att;
    float cmp_rel;
    float cmp_k;
    float cmp_make;
    float cmp_mix;
    uint8_t initialized, last[4];
} px_engine;

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    e->cmp_k = f01(q[0]) * 4.0f;
    e->cmp_att = eb_expf(-1.0f / (0.001f * (1.0f + f01(q[1]) * 49.0f) * sr));
    e->cmp_rel = eb_expf(-1.0f / (0.2f * sr));
    e->cmp_make = db2lin(-6.0f + f01(q[2]) * 18.0f) * (1.0f + e->cmp_k * 0.15f);
    e->cmp_mix = f01(q[3]);
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    float a = px_abs(x);
    float c = (a > e->cmp_env) ? e->cmp_att : e->cmp_rel;
    e->cmp_env = a + (e->cmp_env - a) * c;

    float y = x * e->cmp_make / (1.0f + e->cmp_k * e->cmp_env * 4.0f);
    x = x + (y - x) * e->cmp_mix;

    return x;
}

#define CONTROL_COUNT 4
#define OUTPUT_GAIN 0.7816278046f
#define DRY_SIDE_GAIN (1.f - e->cmp_mix)
#include "process.h"
