// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float mod_buf[1024];
    int mod_w;
    float mod_ph;
    float mod_inc;
    float mod_mix;
    float mod_fb;
    float mod_base;
    float mod_sweep;
    float last_sync_hz;
    uint8_t initialized, last[5];
} px_engine;

INLINE float mod_tap(const px_engine *e, float d)
{
    float pos = (float)e->mod_w - d;
    if (pos < 0.0f) pos += 1024.0f;
    return rd_herm(e->mod_buf, 1023, pos);
}

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float r = f01(q[0]);
    e->mod_inc = llfx_sync_hz(q,0.05f + r * r * 4.95f) / sr;
    e->mod_sweep = f01(q[1]) * 0.008f * sr;
    e->mod_base = (0.0003f + f01(q[2]) * 0.0047f) * sr;
    e->mod_fb = f01(q[3]) * 0.92f;
    e->mod_mix = f01(q[4]);
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    e->mod_ph = wrap1(e->mod_ph + e->mod_inc);

    float tri = lfo_tri(e->mod_ph);
    float wet = mod_tap(e, e->mod_base + e->mod_sweep * (.5f + .5f * tri));
    *side = .4f * e->mod_mix * mod_tap(e, e->mod_base + e->mod_sweep * (.5f - .5f * tri));
    e->mod_buf[e->mod_w] = x + wet * e->mod_fb;
    e->mod_w = (e->mod_w + 1) & 1023;
    return x * (1.f - .5f * e->mod_mix) + wet * .5f * e->mod_mix;
}

#define CONTROL_COUNT 5
#define OUTPUT_GAIN 1.4239672466f
#define DRY_SIDE_GAIN (1.f - .5f * e->mod_mix)
#include "process.h"
