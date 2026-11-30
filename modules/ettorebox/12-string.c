// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

#define SEARCH_OFFSET 512
#define SEARCH_WINDOW 64
#define FIRST_PEAK 0
#include "grain-search.h"

typedef struct {
    GrainSearch search[1];
    float syn_buf[2048];
    int syn_w;
    float syn_ph[3];
    float syn_off[3][2];
    float syn_inc[3];
    float syn_W[3];
    float syn_lvl[3];
    int syn_nv;
    float syn_dry;
    float syn_out;
    float syn_hp;
    float syn_hpk;
    uint8_t initialized, last[3];
} px_engine;

INLINE void syn_voice(px_engine *e, int v, float st, float W, float lvl)
{
    float r = eb_expf(st * 0.05776227f);
    e->syn_inc[v] = (1.0f - r) / W;
    e->syn_W[v] = W;
    e->syn_lvl[v] = lvl;
    if (v >= e->syn_nv) e->syn_nv = v + 1;
}

INLINE float syn_shift(px_engine *e, int v)
{
    return aligned_voice(&e->search[v], e->syn_buf, e->syn_w, &e->syn_ph[v], e->syn_off[v], e->syn_inc[v],
                         e->syn_W[v]);
}

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float a = f01(q[0]);
    float b = f01(q[1]);
    float c = f01(q[2]);
    e->syn_nv = 0;
    e->syn_dry = 0.0f;
    e->syn_out = 1.0f;
    e->syn_hpk = 0.0f;
    syn_voice(e, 0, 12.0f + b * 0.03f, 1000.0f, a * 0.85f);
    e->syn_hpk = opk(sr, 150.0f + c * c * 1500.0f);
    e->syn_dry = 1.0f;
    e->syn_out = 0.0f;
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    float y;
    e->syn_buf[e->syn_w] = x;
    float o = syn_shift(e, 0);
    if (++e->syn_w >= 2048) e->syn_w = 0;
    e->syn_hp += e->syn_hpk * (o - e->syn_hp);
    y = x * e->syn_dry + (o - e->syn_hp) * e->syn_lvl[0];
    return y;
}

#define CONTROL_COUNT 3
#define OUTPUT_GAIN 0.8609937522f
#define DRY_SIDE_GAIN e->syn_dry
#include "process.h"
