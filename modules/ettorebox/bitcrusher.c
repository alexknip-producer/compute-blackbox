// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float sfx_mix;
    int crush_n;
    int crush_k;
    float crush_v;
    float crush_q;
    uint8_t initialized, last[3];
} px_engine;

INLINE void configure(px_engine *e, const uint8_t *q)
{
    int bits = 16 - (int)(f01(q[0]) * 14.0f + 0.5f);
    e->crush_q = eb_powf(2.0f, (float)(bits - 1));
    e->crush_k = 1 + (int)(f01(q[1]) * 39.0f + 0.5f);
    e->sfx_mix = f01(q[2]);
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    if (++e->crush_n >= e->crush_k) {
        float v = x * e->crush_q;
        e->crush_v = (float)(int)(v + (v >= 0.0f ? 0.5f : -0.5f)) / e->crush_q;
        e->crush_n = 0;
    }
    x = x + (e->crush_v - x) * e->sfx_mix;
    return x;
}

#define CONTROL_COUNT 3
#define OUTPUT_GAIN 0.9828788730f
#define DRY_SIDE_GAIN (1.f - e->sfx_mix)
#include "process.h"
