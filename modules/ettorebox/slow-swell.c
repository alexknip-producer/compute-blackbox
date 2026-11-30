// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float cmp_env;
    float cmp_slow;
    float cmp_att;
    float cmp_rel;
    float cmp_make;
    float cmp_sw;
    float cmp_thr;
    float cmp_rise;
    float cmp_slowk;
    float cmp_la[128];
    int cmp_lw;
    uint8_t initialized, last[3];
} px_engine;

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    e->cmp_rise = onepole_k(sr, 0.05f + f01(q[0]) * f01(q[0]) * 1.95f);
    e->cmp_thr = db2lin(-30.0f - f01(q[1]) * 30.0f);
    e->cmp_make = db2lin(-6.0f + f01(q[2]) * 18.0f);
    e->cmp_att = eb_expf(-1.0f / (0.001f * sr));
    e->cmp_rel = eb_expf(-1.0f / (0.05f * sr));
    e->cmp_slowk = onepole_k(sr, 0.03f);
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    float a = px_abs(x);
    float c = (a > e->cmp_env) ? e->cmp_att : e->cmp_rel;
    e->cmp_env = a + (e->cmp_env - a) * c;

    e->cmp_slow += (e->cmp_env - e->cmp_slow) * e->cmp_slowk;
    if (e->cmp_env > 1.5f * e->cmp_slow + e->cmp_thr)
        e->cmp_sw = 0.0f;
    else
        e->cmp_sw += (1.0f - e->cmp_sw) * e->cmp_rise;
    e->cmp_la[e->cmp_lw] = x;
    e->cmp_lw = (e->cmp_lw + 1) & 127;
    x = e->cmp_la[e->cmp_lw] * e->cmp_sw * e->cmp_sw * e->cmp_make;

    return x;
}

#define CONTROL_COUNT 3
#define OUTPUT_GAIN 2.9308932453f
#include "process.h"
