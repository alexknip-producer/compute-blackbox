// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float sfx_ph;
    float sfx_inc;
    float sfx_g;
    float sfx_a;
    float sfx_c;
    int sfx_pat;
    float last_sync_hz;
    uint8_t initialized, last[3];
} px_engine;

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    e->sfx_inc = llfx_sync_hz(q,2.0f + f01(q[0]) * 14.0f) / (16.0f * sr);
    e->sfx_c = f01(q[1]);
    int index = (int)(f01(q[2]) * 7.99f);
    unsigned pairs =
        index < 4 ? (index < 2 ? 0xCCCCAAAAu : 0xB6B6F0F0u) : (index < 6 ? 0xEEEE9249u : 0x8888DB6Du);
    e->sfx_pat = (pairs >> (16 * (index & 1))) & 65535;
    e->sfx_a = onepole_k(sr, 0.002f);
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    e->sfx_ph = wrap1(e->sfx_ph + e->sfx_inc);
    int step = (int)(e->sfx_ph * 16.0f) & 15;
    float tg = ((e->sfx_pat >> (15 - step)) & 1) ? 1.0f : 1.0f - e->sfx_c;
    e->sfx_g += (tg - e->sfx_g) * e->sfx_a;
    if (e->sfx_g < 1e-6f) e->sfx_g = 0.0f;
    x *= e->sfx_g;
    return x;
}

#define CONTROL_COUNT 3
// Zero depth passes both input channels and keeps the clock running.
#define NEUTRAL_DEPTH e->sfx_c
#define OUTPUT_GAIN (1.f + .1994993031f * (e->sfx_c < .5f ? 2.f*e->sfx_c : 1.f))
#define ADVANCE_NEUTRAL() e->sfx_ph = wrap1(e->sfx_ph + frames*e->sfx_inc); e->sfx_g = 1.f
#include "process.h"
