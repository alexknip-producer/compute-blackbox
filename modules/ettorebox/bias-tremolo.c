// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float mod_ph;
    float mod_inc;
    float mod_depth;
    float mod_shape;
    float last_sync_hz;
    uint8_t initialized, last[3];
} px_engine;

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float r = f01(q[0]);
    e->mod_inc = llfx_sync_hz(q,1.0f + r * r * 11.0f) / sr;
    e->mod_depth = f01(q[1]);
    e->mod_shape = f01(q[2]);
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    e->mod_ph = wrap1(e->mod_ph + e->mod_inc);
    float l = lfo_sin(e->mod_ph);
    float sq = l > 0.0f ? 1.0f : -1.0f, sh = l + (sq - l) * e->mod_shape;
    float g = 1.0f - e->mod_depth * (0.5f + 0.5f * sh);
    x = px_tanh(x * g * 1.2f) * 0.85f;
    return x;
}

#define CONTROL_COUNT 3
#define OUTPUT_GAIN 1.3335214322f
#include "process.h"
