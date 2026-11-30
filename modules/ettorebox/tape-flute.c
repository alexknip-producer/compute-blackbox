// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float syn_buf[2048 + 256];
    int anchor, dec_anchor, tracking, fine_start, fine_count, fine_best;
    float cumulative, period8, clarity;
    int syn_w;
    float syn_dry;
    float syn_out;
    float syn_env;
    float syn_slow;
    float syn_ea;
    float syn_er;
    float syn_kg;
    float syn_ka;
    float syn_kr;
    float syn_thr;
    int syn_key;
    uint32_t syn_rnd;
    int syn_snap;
    float syn_lfo[3];
    float syn_linc[2];
    px_bq syn_f[6];
    float syn_lp;
    float syn_lpk;
    float syn_f0;
    float syn_f0t;
    float syn_glk;
    float syn_oph;
    float syn_wave;
    float syn_fenv;
    float syn_fdk;
    float syn_pwd;
    float px_mt_d[94];
    float px_mt_df[24];
    int px_mt_dw;
    int px_mt_cn;
    int px_mt_un;
    int px_flu_n;
    int px_flu_c;
    uint8_t initialized, last[5];
} px_engine;

INLINE void mt_filters(px_engine *e, float sr)
{
    bq_lowpass(&e->syn_f[0], sr, 1400.0f, 0.54f);
    bq_lowpass(&e->syn_f[1], sr, 1400.0f, 1.31f);
    bq_highpass(&e->syn_f[2], sr, 60.0f, 0.7f);
    e->syn_lpk = opk(sr, 300.0f);
    e->syn_thr = 0.001f;
}

INLINE float flute_att_ms(float x) { return 20.0f + x * x * 480.0f; }

INLINE void flu_note(px_engine *e, float f, float clear, int now)
{
    const float st = 17.312340f * eb_logf(f * (1.0f / 440.0f));
    const int n = st >= 0.0f ? (int)(st + 0.5f) : -(int)(0.5f - st);
    if (!now) {
        if (e->px_flu_n != -1000 && st < (float)e->px_flu_n + 0.6f && st > (float)e->px_flu_n - 0.6f) {
            e->px_mt_cn = 0;
            return;
        }
        if (clear > 0.15f) {
            e->px_mt_cn = 0;
            return;
        }
        if (!e->px_mt_cn || n != e->px_flu_c) {
            e->px_flu_c = n;
            e->px_mt_cn = 1;
            return;
        }
        if (++e->px_mt_cn < 3) return;
    }
    e->px_flu_n = n;
    e->px_mt_cn = 0;
    e->syn_f0 = e->syn_f0t = 440.0f * eb_powf(2.0f, (float)n * (1.0f / 12.0f));
}

INLINE void mono_est(px_engine *e, float f, float clear)
{
    if (f < 55.0f || f > 1500.0f) {
        if (++e->px_mt_un >= 8) e->syn_snap = 1;
        return;
    }
    e->px_mt_un = 0;
    if (e->syn_snap) {
        if (clear < 0.3f) {
            flu_note(e, f, clear, 1);
            e->syn_snap = 0;
            e->px_mt_cn = 0;
        }
        return;
    }
    flu_note(e, f, clear, 0);
}

#include "tracker.h"

INLINE void mt_feed(px_engine *e, float x)
{
    const float tq = bq_run(&e->syn_f[1], bq_run(&e->syn_f[0], bq_run(&e->syn_f[2], x)));
    e->syn_lp += e->syn_lpk * (tq - e->syn_lp);
    e->syn_buf[e->syn_w] = e->syn_lp;
    e->syn_w = (e->syn_w + 1) & 2047;
    if (!(e->syn_w & 7)) {
        e->syn_buf[2048 + e->px_mt_dw] = e->syn_lp;
        e->px_mt_dw = (e->px_mt_dw + 1) & (256 - 1);
    }
    tracker_step(e);
}

INLINE float syn_flute(px_engine *e, float x)
{
    float y;
    const float a = px_abs(x);
    e->syn_env += (a - e->syn_env) * (a > e->syn_env ? e->syn_ea : e->syn_er);
    e->syn_slow += (e->syn_env - e->syn_slow) * e->syn_glk;
    const int on = e->syn_key ? (e->syn_env > e->syn_thr * 0.5f) : (e->syn_env > e->syn_thr * 1.5f);
    if (on && !e->syn_key) {
        e->syn_snap = 1;
        e->syn_fenv = 1.0f;
    } else if (on && e->syn_env > 1.6f * e->syn_slow + e->syn_thr)
        e->syn_fenv = 1.0f;
    mt_feed(e, x);
    e->syn_key = on;
    e->syn_kg +=
        ((on && !e->syn_snap && e->syn_f0 > 0.0f ? 1.0f : 0.0f) - e->syn_kg) * (on ? e->syn_ka : e->syn_kr);
    if (e->syn_kg < 1e-6f) e->syn_kg = 0.0f;
    e->syn_f0 += (e->syn_f0t - e->syn_f0) * e->syn_glk;
    e->syn_lfo[0] = wrap1(e->syn_lfo[0] + e->syn_linc[0]);
    e->syn_lfo[1] = wrap1(e->syn_lfo[1] + e->syn_linc[1]);
    const float dev = e->syn_pwd * (0.004f * lfo_sin(e->syn_lfo[0]) + 0.0015f * lfo_sin(e->syn_lfo[1]));
    float dt = e->syn_f0 * (1.0f + dev) / 48000.f;
    if (dt > 0.45f) dt = 0.45f;
    e->syn_oph += dt;
    if (e->syn_oph >= 1.0f) e->syn_oph -= 1.0f;
    const float p1 = e->syn_oph, p2 = wrap1(p1 + p1), p3 = wrap1(p2 + p1);
    const float o = sin_hq(p1) + 0.22f * lfo_sin(p2) + 0.07f * lfo_sin(p3);
    e->syn_rnd = e->syn_rnd * 1664525u + 1013904223u;
    const float nz = (float)(e->syn_rnd >> 8) * (2.0f / 16777216.0f) - 1.0f;
    const float br = bq_run(&e->syn_f[3], nz) * (0.05f + 0.35f * e->syn_fenv) * e->syn_wave;
    e->syn_fenv *= e->syn_fdk;
    const float lv = 0.55f + 0.45f * (e->syn_env * 6.0f > 1.0f ? 1.0f : e->syn_env * 6.0f);
    y = (0.5f * o + br) * e->syn_kg * lv;
    y = px_tanh(y * 1.5f) * 0.67f;
    y = bq_run(&e->syn_f[5], bq_run(&e->syn_f[4], y));
    return y * e->syn_out + x * e->syn_dry;
}

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float a = f01(q[0]);
    float b = f01(q[1]);
    float c = f01(q[2]);
    float d = f01(q[3]);
    float f = f01(q[4]);
    e->syn_dry = 0.0f;
    e->syn_out = 1.0f;
    e->syn_ea = onepole_k(sr, 0.001f);
    e->syn_er = onepole_k(sr, 0.03f);
    e->syn_thr = 0.003f;
    e->syn_ka = onepole_k(sr, 0.003f);
    e->syn_kr = onepole_k(sr, 0.02f);
    e->syn_lpk = opk(sr, 3000.0f);
    e->syn_glk = onepole_k(sr, 0.012f);
    e->syn_fdk = eb_expf(-1.0f / (0.35f * sr));
    mt_filters(e, sr);
    bq_bandpass(&e->syn_f[3], sr, 2600.0f, 0.9f);
    bq_lowpass(&e->syn_f[4], sr, 2500.0f + d * 6000.0f, 0.7f);
    bq_highpass(&e->syn_f[5], sr, 120.0f, 0.7f);
    e->syn_ka = onepole_k(sr, flute_att_ms(a) * 0.001f * 0.45f);
    e->syn_kr = onepole_k(sr, 0.04f);
    e->syn_ea = onepole_k(sr, 0.001f);
    e->syn_er = onepole_k(sr, 0.03f);
    e->syn_wave = b;
    e->syn_pwd = c;
    e->syn_linc[0] = 0.55f / sr;
    e->syn_linc[1] = 7.3f / sr;
    e->syn_fdk = eb_expf(-1.0f / (0.06f * sr));
    e->syn_dry = f;
    e->syn_out = 0.3f;
}

INLINE float process_sample(px_engine *e, float x, float *side) { return syn_flute(e, x); }

#define CONTROL_COUNT 5
#define OUTPUT_GAIN 0.4212112868f
INLINE void initialize(px_engine *e, const uint8_t *q) { e->px_flu_n = -1000; }
#define INITIALIZE initialize
#define DRY_SIDE_GAIN e->syn_dry
#include "process.h"
