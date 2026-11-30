// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

#define SEARCH_OFFSET 512
#define SEARCH_WINDOW 64
#define FIRST_PEAK 0
#include "grain-search.h"

typedef struct {
    GrainSearch search[2];
    float syn_buf[2048];
    int syn_w;
    float syn_cb[1024];
    int syn_cw;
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
    float syn_click;
    float syn_lfo[3];
    float syn_linc[2];
    float syn_cdep[2];
    float syn_cbase;
    px_bq syn_f[6];
    int syn_nf;
    float syn_lp;
    float syn_lpk;
    float syn_hp;
    uint8_t initialized, last[5];
} px_engine;

INLINE float syn_att_ms(float x) { return 10.0f + x * x * 1490.0f; }

INLINE float syn_rel_ms(float x) { return 50.0f + x * x * 2950.0f; }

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

INLINE float syn_tap(const px_engine *e, float d)
{
    float pos = (float)e->syn_cw - d;
    if (pos < 0.0f) pos += (float)1024;
    return rd_frac(e->syn_cb, 1024 - 1, pos);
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
    e->syn_nf = 0;
    e->syn_cdep[0] = e->syn_cdep[1] = 0.0f;
    e->syn_ea = onepole_k(sr, 0.001f);
    e->syn_er = onepole_k(sr, 0.03f);
    e->syn_sr2 = onepole_k(sr, 0.15f);
    e->syn_thr = 0.003f;
    e->syn_ka = onepole_k(sr, 0.003f);
    e->syn_kr = onepole_k(sr, 0.02f);
    e->syn_lpk = opk(sr, 3000.0f);
    float oct = d;
    e->syn_ka = onepole_k(sr, syn_att_ms(a) * 0.001f);
    e->syn_kr = onepole_k(sr, syn_rel_ms(b) * 0.001f);
    float n = 1.0f / (1.0f + oct * 0.8f + 0.3f);
    e->syn_d8 = n;
    syn_voice(e, 0, 12.0f, 1000.0f, oct * 0.8f * n);
    syn_voice(e, 1, -12.0f, 1400.0f, 0.3f * n);
    e->syn_cdep[0] = 0.0015f * sr;
    e->syn_cdep[1] = 0.00025f * sr;
    e->syn_linc[0] = 0.6f / sr;
    e->syn_linc[1] = 6.0f / sr;
    e->syn_cbase = 0.007f * sr;

    float f1 = 300.0f + c * 430.0f, f2 = 870.0f + c * 220.0f, f3 = 2240.0f + c * 200.0f;
    bq_bandpass(&e->syn_f[0], sr, f1, 3.0f);
    bq_bandpass(&e->syn_f[1], sr, f2, 5.0f);
    bq_bandpass(&e->syn_f[2], sr, f3, 7.0f);
    e->syn_nf = 3;
    e->syn_lpk = opk(sr, 4000.0f);
    e->syn_out = 0.96f;

    e->syn_dry = f;
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    float y;
    float xs = syn_keys(e, x);
    e->syn_buf[e->syn_w] = xs;
    y = xs * e->syn_d8 + syn_shift(e, 0) * e->syn_lvl[0] + syn_shift(e, 1) * e->syn_lvl[1];
    if (++e->syn_w >= 2048) e->syn_w = 0;
    if (e->syn_nf)
        y = bq_run(&e->syn_f[0], y) + 0.6f * bq_run(&e->syn_f[1], y) + 0.35f * bq_run(&e->syn_f[2], y) +
            0.12f * y;
    e->syn_lp += e->syn_lpk * (y - e->syn_lp);
    e->syn_hp += e->syn_lpk * (e->syn_lp - e->syn_hp);
    e->syn_cb[e->syn_cw] = e->syn_hp;
    e->syn_lfo[0] = wrap1(e->syn_lfo[0] + e->syn_linc[0]);
    e->syn_lfo[1] = wrap1(e->syn_lfo[1] + e->syn_linc[1]);
    float w = 0.0f;
    for (int i = 0; i < 3; i++) {
        float o = (float)i * 0.33333f;
        w += syn_tap(e, e->syn_cbase + e->syn_cdep[0] * lfo_sin(wrap1(e->syn_lfo[0] + o)) +
                            e->syn_cdep[1] * lfo_sin(wrap1(e->syn_lfo[1] + o)));
    }
    if (++e->syn_cw >= 1024) e->syn_cw = 0;
    y = px_tanh(w * 0.4f) * 2.5f;
    return y * e->syn_kg * e->syn_out + x * e->syn_dry;
}

#define CONTROL_COUNT 5
#define OUTPUT_GAIN 0.5122712703f
#define DRY_SIDE_GAIN e->syn_dry
#include "process.h"
