// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float mod_ph;
    float mod_inc;
    float mod_depth;
    float trem_g;
    float trem_att;
    float trem_rel;
    float last_sync_hz;
    uint8_t initialized, last[2];
} px_engine;

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float r = f01(q[0]);
    float hz = llfx_sync_hz(q,1.f+r*r*9.f);
    e->mod_inc = hz / sr;
    e->mod_depth = f01(q[1]);
    e->trem_att = onepole_k(sr, 0.005f);
    e->trem_rel = onepole_k(sr, 0.2f - ((hz > 10.f ? 10.f : hz) - 1.f) * 0.0167f);
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    e->mod_ph = wrap1(e->mod_ph + e->mod_inc);
    float l = lfo_sin(e->mod_ph);
    float tg = 1.0f - e->mod_depth * (0.5f + 0.5f * l);
    e->trem_g += (tg - e->trem_g) * (tg < e->trem_g ? e->trem_att : e->trem_rel);
    x *= e->trem_g;
    return x;
}

#define CONTROL_COUNT 2
// Zero depth passes both input channels and keeps the clock running.
#define NEUTRAL_DEPTH e->mod_depth
#define OUTPUT_GAIN (1.f + .5867189190f * (e->mod_depth < .5f ? 2.f*e->mod_depth : 1.f))
#define ADVANCE_NEUTRAL() e->mod_ph = wrap1(e->mod_ph + frames*e->mod_inc); e->trem_g = 1.f
#include "process.h"
