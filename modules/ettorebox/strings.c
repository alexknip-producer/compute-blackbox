// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

#define SEARCH_OFFSET 640
#define SEARCH_WINDOW 256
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
    float syn_pk;
    float syn_click;
    float syn_lfo[3];
    float syn_linc[2];
    float syn_cdep[2];
    float syn_cbase;
    px_bq syn_f[6];
    int syn_nf;
    float syn_hp;
    float syn_hpk;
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

INLINE float syn_tap(const px_engine *e, float d)
{
    float pos = (float)e->syn_cw - d;
    if (pos < 0.0f) pos += (float)1024;
    return rd_frac(e->syn_cb, 1024 - 1, pos);
}

INLINE float syn_strings(px_engine *e, float x)
{
    float y;
    const float a = px_abs(x);
    e->syn_env += (a - e->syn_env) * (a > e->syn_env ? e->syn_ea : e->syn_er);
    const int pick = e->syn_env > 1.8f * e->syn_slow + e->syn_thr;
    e->syn_slow += (e->syn_env - e->syn_slow) * (e->syn_env > e->syn_slow ? e->syn_ea : e->syn_sr2);
    const int on = e->syn_key ? (e->syn_env > e->syn_thr * 0.5f) : (e->syn_env > e->syn_thr);
    if (pick && e->syn_key) e->syn_click = 1.0f;
    e->syn_key = on;
    e->syn_kg += ((on ? 1.0f : 0.0f) - e->syn_kg) * (on ? e->syn_ka : e->syn_kr);
    if (e->syn_kg < 1e-6f) e->syn_kg = 0.0f;
    e->syn_perc += (e->syn_click - e->syn_perc) * 0.0075f;
    e->syn_click *= e->syn_pk;
    const float g = 0.1f / (e->syn_slow + 0.003f);
    float xs = x * (g > 10.0f ? 10.0f : g);
    e->syn_hp += e->syn_hpk * (xs - e->syn_hp);
    xs += px_tanh((xs - e->syn_hp) * 3.0f) * 0.12f;
    e->syn_buf[e->syn_w] = xs;
    y = xs * e->syn_d8;
    if (e->syn_lvl[0] > 0.0f)
        y += aligned_voice(&e->search[0], e->syn_buf, e->syn_w, &e->syn_ph[0], e->syn_off[0], e->syn_inc[0],
                           e->syn_W[0]) *
             e->syn_lvl[0];
    if (e->syn_lvl[1] > 0.0f)
        y += aligned_voice(&e->search[1], e->syn_buf, e->syn_w, &e->syn_ph[1], e->syn_off[1], e->syn_inc[1],
                           e->syn_W[1]) *
             e->syn_lvl[1];
    if (++e->syn_w >= 2048) e->syn_w = 0;
    for (int i = 0; i < e->syn_nf; i++)
        y = bq_run(&e->syn_f[i], y);
    e->syn_cb[e->syn_cw] = y;
    e->syn_lfo[0] = wrap1(e->syn_lfo[0] + e->syn_linc[0]);
    e->syn_lfo[1] = wrap1(e->syn_lfo[1] + e->syn_linc[1]);
    float w = 0.0f;
    w += syn_tap(e, e->syn_cbase * 1.f + e->syn_cdep[0] * lfo_sin(wrap1(e->syn_lfo[0] + 0.f)) +
                        e->syn_cdep[1] * lfo_sin(wrap1(e->syn_lfo[1] + 0.f)));
    w += syn_tap(e, e->syn_cbase * 1.4f + e->syn_cdep[0] * lfo_sin(wrap1(e->syn_lfo[0] + .29f)) +
                        e->syn_cdep[1] * lfo_sin(wrap1(e->syn_lfo[1] + .61f)));
    w += syn_tap(e, e->syn_cbase * 1.8f + e->syn_cdep[0] * lfo_sin(wrap1(e->syn_lfo[0] + .53f)) +
                        e->syn_cdep[1] * lfo_sin(wrap1(e->syn_lfo[1] + .17f)));
    w += syn_tap(e, e->syn_cbase * 2.3f + e->syn_cdep[0] * lfo_sin(wrap1(e->syn_lfo[0] + .77f)) +
                        e->syn_cdep[1] * lfo_sin(wrap1(e->syn_lfo[1] + .83f)));
    if (++e->syn_cw >= 1024) e->syn_cw = 0;
    y = 0.3f * w + 0.25f * y;
    return y * e->syn_kg * (1.0f - 0.65f * e->syn_perc) * e->syn_out + x * e->syn_dry;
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
    e->syn_hpk = 0.0f;
    e->syn_pk = eb_expf(-1.0f / (0.3f * sr));
    const float att = syn_att_ms(a) * 0.001f, rel = syn_rel_ms(b) * 0.001f;
    e->syn_ka = onepole_k(sr, att * 0.45f);
    e->syn_kr = onepole_k(sr, rel * 0.45f);
    e->syn_ea = onepole_k(sr, 0.002f);
    e->syn_er = onepole_k(sr, 0.05f);
    e->syn_sr2 = onepole_k(sr, 0.25f);
    syn_voice(e, 0, -12.0f, 1024.0f, c < 0.5f ? c * 1.6f : 0.8f);
    syn_voice(e, 1, 12.0f, 1024.0f, c > 0.5f ? c - 0.5f : 0.0f);
    e->syn_d8 = 1.0f;
    e->syn_cbase = 0.007f * sr;
    e->syn_cdep[0] = 0.0002f * sr;
    e->syn_cdep[1] = 0.0015f * sr;
    e->syn_linc[0] = 5.5f / sr;
    e->syn_linc[1] = 0.37f / sr;
    e->syn_hpk = opk(sr, 2000.0f);
    e->syn_pk = eb_expf(-1.0f / (att * 0.35f * sr + 1.0f));
    bq_highpass(&e->syn_f[0], sr, 65.0f, 0.7f);
    bq_peak(&e->syn_f[1], sr, 280.0f, 1.0f, 2.0f);
    bq_peak(&e->syn_f[2], sr, 1100.0f, 1.2f, -3.0f);
    bq_peak(&e->syn_f[3], sr, 2800.0f, 0.9f, 2.0f + d * 4.0f);
    bq_lowpass(&e->syn_f[4], sr, 3500.0f + d * 6500.0f, 0.7f);
    e->syn_nf = 5;
    e->syn_dry = f;
    e->syn_out = 0.5f;
}

INLINE float process_sample(px_engine *e, float x, float *side) { return syn_strings(e, x); }

#define CONTROL_COUNT 5
#define OUTPUT_GAIN 0.7177942913f
#define DRY_SIDE_GAIN e->syn_dry
#include "process.h"
