// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float mod_ph;
    float mod_inc;
    float mod_depth;
    px_bq mod_lp;
    float last_sync_hz;
    uint8_t initialized, last[3];
} px_engine;

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float r = f01(q[0]);
    e->mod_inc = llfx_sync_hz(q,1.0f + r * r * 9.0f) / sr;
    e->mod_depth = f01(q[1]);
    bq_lowpass(&e->mod_lp, sr, 300.0f + f01(q[2]) * 900.0f, 0.6f);
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    e->mod_ph = wrap1(e->mod_ph + e->mod_inc);
    float l = lfo_sin(e->mod_ph);
    float lo = bq_run(&e->mod_lp, x), hi = x - lo;
    float m = 0.5f + 0.5f * l;
    x = lo * (1.0f - e->mod_depth * m) + hi * (1.0f - e->mod_depth * (1.0f - m));
    x *= 1.0f + 0.5f * e->mod_depth;
    return x;
}

#define CONTROL_COUNT 3
// Zero depth passes both input channels and keeps the clock running.
#define NEUTRAL_DEPTH e->mod_depth
#define OUTPUT_GAIN (1.f + .0104155005f * (e->mod_depth < .5f ? 2.f*e->mod_depth : 1.f))
#define ADVANCE_NEUTRAL() e->mod_ph = wrap1(e->mod_ph + frames*e->mod_inc)
#include "process.h"
