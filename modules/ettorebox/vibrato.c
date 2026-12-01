// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float mod_buf[512];
    int mod_w;
    float mod_ph;
    float mod_inc;
    float mod_fb;
    float mod_base;
    float mod_sweep;
    float last_sync_hz;
    uint8_t initialized, last[2];
} px_engine;

INLINE float mod_tap(const px_engine *e, float d)
{
    float pos = (float)e->mod_w - d;
    if (pos < 0.0f) pos += 512.0f;
    return rd_herm(e->mod_buf, 511, pos);
}

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float r = f01(q[0]);
    e->mod_inc = llfx_sync_hz(q,2.0f + r * r * 12.0f) / sr;
    e->mod_base = 0.005f * sr;
    e->mod_sweep = f01(q[1]) * 0.004f * sr;
    e->mod_fb = 0;
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    e->mod_ph = wrap1(e->mod_ph + e->mod_inc);

    float wet = mod_tap(e, e->mod_base + e->mod_sweep * (.5f + .5f * lfo_sin(e->mod_ph)));
    e->mod_buf[e->mod_w] = x;
    e->mod_w = (e->mod_w + 1) & 511;
    return wet;
}

#define CONTROL_COUNT 2
#define OUTPUT_GAIN 1.0034598491f
#include "process.h"
