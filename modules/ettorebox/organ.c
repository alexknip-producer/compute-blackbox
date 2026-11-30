// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

#define SEARCH_OFFSET 512
#define SEARCH_WINDOW 64
#define FIRST_PEAK 0
#include "grain-search.h"

typedef struct {
    GrainSearch search[3];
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
    float syn_d8;
    float syn_env;
    float syn_slow;
    float syn_ea;
    float syn_er;
    float syn_sr2;
    float syn_kg;
    float syn_ka;
    float syn_kr;
    float syn_thr;
    int syn_key;
    float syn_perc;
    float syn_pk;
    float syn_plvl;
    float syn_click;
    float syn_clk;
    uint32_t syn_rnd;
    float syn_lp;
    float syn_lpk;
    uint8_t initialized, last[5];
} px_engine;

INLINE void syn_voice(px_engine *e, int v, float st, float W, float lvl)
{
    float r = eb_expf(st * 0.05776227f);
    e->syn_inc[v] = (1.0f - r) / W;
    e->syn_W[v] = W;
    e->syn_lvl[v] = lvl;
    if (v >= e->syn_nv) e->syn_nv = v + 1;
}

INLINE float syn_keys(px_engine *e, float x)
{
    float a = px_abs(x);
    e->syn_env += (a - e->syn_env) * (a > e->syn_env ? e->syn_ea : e->syn_er);
    e->syn_slow += (e->syn_env - e->syn_slow) * (e->syn_env > e->syn_slow ? e->syn_ea : e->syn_sr2);
    int on = e->syn_key ? (e->syn_env > e->syn_thr * 0.5f) : (e->syn_env > e->syn_thr);
    if (on && !e->syn_key) {
        e->syn_perc = 1.0f;
        e->syn_click = 1.0f;
    }
    e->syn_key = on;
    e->syn_kg += ((on ? 1.0f : 0.0f) - e->syn_kg) * (on ? e->syn_ka : e->syn_kr);
    if (e->syn_kg < 1e-6f) e->syn_kg = 0.0f;
    float g = 0.25f / (e->syn_slow + 0.004f);
    return x * (g > 12.0f ? 12.0f : g);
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
    float d = f01(q[3]);
    float f = f01(q[4]);
    e->syn_nv = 0;
    e->syn_dry = 0.0f;
    e->syn_d8 = 0.0f;
    e->syn_out = 1.0f;
    e->syn_plvl = 0.0f;
    e->syn_clk = 0.0f;
    e->syn_ea = onepole_k(sr, 0.001f);
    e->syn_er = onepole_k(sr, 0.03f);
    e->syn_sr2 = onepole_k(sr, 0.15f);
    e->syn_thr = 0.003f;
    e->syn_ka = onepole_k(sr, 0.003f);
    e->syn_kr = onepole_k(sr, 0.02f);
    e->syn_lpk = opk(sr, 3000.0f);
    e->syn_pk = eb_expf(-1.0f / (0.3f * sr));
    float n = 1.0f / (0.35f + a + b + c);
    syn_voice(e, 0, -12.0f, 1400.0f, a * n * 1.3f);
    syn_voice(e, 1, 12.0f, 1000.0f, c * n);
    e->syn_d8 = b * n;
    if (d > 0.0f) {
        syn_voice(e, 2, 19.0f, 700.0f, 0.0f);
        e->syn_plvl = d * n * 1.6f;
    }
    e->syn_clk = 0.08f;
    e->syn_dry = f;
    e->syn_out = 1.1f;
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    float y;
    float xs = syn_keys(e, x);
    e->syn_buf[e->syn_w] = xs;
    e->syn_lp += e->syn_lpk * (xs - e->syn_lp);
    y = e->syn_lp * e->syn_d8 + syn_shift(e, 0) * e->syn_lvl[0] + syn_shift(e, 1) * e->syn_lvl[1];
    if (e->syn_nv > 2) {
        if (e->syn_perc > 0.002f) {
            y += syn_shift(e, 2) * e->syn_plvl * e->syn_perc;
            e->syn_perc *= e->syn_pk;
        }
    }
    if (++e->syn_w >= 2048) e->syn_w = 0;
    if (e->syn_click > 1e-4f) {
        e->syn_rnd = e->syn_rnd * 1664525u + 1013904223u;
        y += ((float)(e->syn_rnd >> 8) * (2.0f / 16777216.0f) - 1.0f) * e->syn_click * e->syn_clk;
        e->syn_click *= 0.985f;
    }
    y = px_tanh(y * 1.3f) * 0.77f;
    return y * e->syn_kg * e->syn_out + x * e->syn_dry;
}

#define CONTROL_COUNT 5
#define OUTPUT_GAIN 0.2133044913f
#define DRY_SIDE_GAIN e->syn_dry
#include "process.h"
