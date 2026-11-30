// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

#define SEARCH_OFFSET 640
#define SEARCH_WINDOW 256
#define FIRST_PEAK 1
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
    px_bq syn_f[6];
    int syn_nf;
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

INLINE int syn_bari_st(int v) { return -1 - (int)((float)v * 0.01f * 11.99f); }

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float b = f01(q[1]);
    float c = f01(q[2]);
    e->syn_nv = 0;
    e->syn_dry = 0.0f;
    e->syn_out = 1.0f;
    e->syn_nf = 0;
    syn_voice(e, 0, (float)syn_bari_st(q[0]), 448.0f, c);
    bq_lowshelf(&e->syn_f[0], sr, 180.0f, b * 6.0f);
    bq_highshelf(&e->syn_f[1], sr, 3500.0f, -b * 4.0f);
    e->syn_nf = 2;
    e->syn_dry = 1.0f - c;
    e->syn_out = 1.0f;
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    float y;
    e->syn_buf[e->syn_w] = x;
    y = x * e->syn_dry + aligned_voice(&e->search[0], e->syn_buf, e->syn_w, &e->syn_ph[0], e->syn_off[0],
                                       e->syn_inc[0], e->syn_W[0]) *
                             e->syn_lvl[0];
    if (++e->syn_w >= 2048) e->syn_w = 0;
    for (int i = 0; i < e->syn_nf; i++)
        y = bq_run(&e->syn_f[i], y);
    return y;
}

#define CONTROL_COUNT 3
#define OUTPUT_GAIN 1.4588142603f
#include "process.h"
