// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

#define SEARCH_OFFSET 512
#define SEARCH_WINDOW 64
#define FIRST_PEAK 0
#include "grain-search.h"

typedef struct {
    GrainSearch search[2];
    float ps_buf[2048];
    int ps_w;
    int ps_nv;
    float ps_ph[2];
    float ps_inc[2];
    float ps_W[2];
    float ps_lvl[2];
    float ps_off[2][2];
    float ps_dry;
    uint8_t initialized, last[2];
} px_engine;

INLINE void configure(px_engine *e, const uint8_t *q)
{
    float c = 3.0f + f01(q[0]) * 27.0f, m = f01(q[1]);
    float r0 = eb_expf(c * 0.000577623f), r1 = eb_expf(-c * 0.000577623f);
    e->ps_nv = 2;
    e->ps_dry = 1.0f - 0.5f * m;
    e->ps_W[0] = 1200.0f;
    e->ps_inc[0] = (1.0f - r0) / 1200.0f;
    e->ps_lvl[0] = 0.6f * m;
    e->ps_W[1] = 1100.0f;
    e->ps_inc[1] = (1.0f - r1) / 1100.0f;
    e->ps_lvl[1] = 0.6f * m;
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    e->ps_buf[e->ps_w] = x;
    float y = x * e->ps_dry;
    for (int v = 0; v < e->ps_nv; v++)
        y += aligned_voice(&e->search[v], e->ps_buf, e->ps_w, &e->ps_ph[v], e->ps_off[v], e->ps_inc[v],
                           e->ps_W[v]) *
             e->ps_lvl[v];
    if (++e->ps_w >= 2048) e->ps_w = 0;
    x = y;
    return x;
}

#define CONTROL_COUNT 2
#define OUTPUT_GAIN 1.1871347010f
INLINE void initialize(px_engine *e, const uint8_t *q) { e->ps_ph[1] = 0.37f; }
#define INITIALIZE initialize
#define DRY_SIDE_GAIN e->ps_dry
#include "process.h"
