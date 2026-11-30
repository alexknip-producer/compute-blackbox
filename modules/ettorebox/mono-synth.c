// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float syn_buf[2048 + 256];
    int anchor, dec_anchor, tracking, fine_start, fine_count, fine_best;
    float cumulative, period8, clarity;
    int syn_w;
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
    int syn_snap;
    px_bq syn_f[6];
    float syn_lp;
    float syn_lpk;
    float syn_p1;
    float syn_p2;
    float syn_f0;
    float syn_f0t;
    float syn_glk;
    float syn_oph;
    float syn_mul;
    float syn_wave;
    float syn_lad[4];
    float syn_cut;
    float syn_res;
    float syn_ea2;
    float syn_fenv;
    float syn_fdk;
    float px_mt_cf;
    float px_mt_d[94];
    float px_mt_df[24];
    int px_mt_dw;
    int px_mt_cn;
    int px_mt_un;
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

INLINE int syn_oct(int v) { return v < 34 ? -1 : (v < 67 ? 0 : 1); }

INLINE void mono_est(px_engine *e, float f, float clear)
{
    if (f < 55.0f || f > 1500.0f) {
        if (++e->px_mt_un >= 8) e->syn_snap = 1;
        return;
    }
    e->px_mt_un = 0;
    if (e->syn_snap) {
        if (clear < 0.3f) {
            e->syn_f0 = e->syn_f0t = f;
            e->syn_snap = 0;
            e->px_mt_cn = 0;
        }
        return;
    }

    const float r = f / e->syn_f0t;
    if (r > 0.97f && r < 1.03f) {
        e->syn_f0t = f;
        e->px_mt_cn = 0;
        return;
    }
    if (e->px_mt_cn && f > e->px_mt_cf * 0.97f && f < e->px_mt_cf * 1.03f) {
        e->syn_f0 = e->syn_f0t = f;
        e->px_mt_cn = 0;
        return;
    }
    e->px_mt_cf = f;
    e->px_mt_cn = 1;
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

INLINE float polyblep(float t, float dt)
{
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

INLINE float syn_saw(float ph, float dt) { return 2.0f * ph - 1.0f - polyblep(ph, dt); }

INLINE float syn_ladder(px_engine *e, float in, float fc)
{
    if (fc > 48000.f * 0.42f) fc = 48000.f * 0.42f;
    float wc = 3.14159265f * fc / 48000.f, g = wc / (1.0f + wc);
    float u = px_tanh(in - e->syn_res * 4.0f * e->syn_lad[3]);
    e->syn_lad[0] += g * (u - e->syn_lad[0]);
    e->syn_lad[1] += g * (e->syn_lad[0] - e->syn_lad[1]);
    e->syn_lad[2] += g * (e->syn_lad[1] - e->syn_lad[2]);
    e->syn_lad[3] += g * (e->syn_lad[2] - e->syn_lad[3]);
    return e->syn_lad[3] * (1.0f + e->syn_res * 1.5f);
}

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float a = f01(q[0]);
    float c = f01(q[2]);
    float d = f01(q[3]);
    float f = f01(q[4]);
    e->syn_out = 1.0f;
    e->syn_ea = onepole_k(sr, 0.001f);
    e->syn_er = onepole_k(sr, 0.03f);
    e->syn_ea2 = onepole_k(sr, 0.02f);
    e->syn_thr = 0.003f;
    e->syn_ka = onepole_k(sr, 0.003f);
    e->syn_kr = onepole_k(sr, 0.02f);
    e->syn_lpk = opk(sr, 3000.0f);
    e->syn_glk = onepole_k(sr, 0.012f);
    e->syn_fdk = eb_expf(-1.0f / (0.35f * sr));
    mt_filters(e, sr);
    e->syn_wave = a;
    e->syn_mul = syn_oct(q[1]) < 0 ? 0.5f : (syn_oct(q[1]) > 0 ? 2.0f : 1.0f);
    e->syn_cut = 60.0f * eb_powf(150.0f, c);
    e->syn_res = d * 0.92f;
    e->syn_fenv = 0.0f;
    e->syn_ea2 = f;
    e->syn_ka = onepole_k(sr, 0.002f);
    e->syn_kr = onepole_k(sr, 0.06f);
    e->syn_out = 0.27f;
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    float y;
    float a = px_abs(x);
    e->syn_env += (a - e->syn_env) * (a > e->syn_env ? e->syn_ea : e->syn_er);
    e->syn_slow += (e->syn_env - e->syn_slow) * e->syn_glk;
    int on = e->syn_key ? (e->syn_env > e->syn_thr * 0.5f) : (e->syn_env > e->syn_thr * 1.5f);
    if (on && !e->syn_key) {
        e->syn_snap = 1;
        e->syn_p1 = e->syn_p2 = 0.0f;
    }
    mt_feed(e, x);
    if ((on && !e->syn_key) || e->syn_env > 1.6f * e->syn_slow + e->syn_thr) e->syn_fenv = 1.0f;
    e->syn_key = on;
    e->syn_kg +=
        ((on && !e->syn_snap && e->syn_f0 > 0.0f ? 1.0f : 0.0f) - e->syn_kg) * (on ? e->syn_ka : e->syn_kr);
    if (e->syn_kg < 1e-6f) e->syn_kg = 0.0f;
    e->syn_f0 += (e->syn_f0t - e->syn_f0) * e->syn_glk;
    float fr = e->syn_f0 * e->syn_mul, dt = fr / 48000.f;
    if (dt > 0.45f) dt = 0.45f;
    e->syn_oph += dt;
    if (e->syn_oph >= 1.0f) e->syn_oph -= 1.0f;
    float saw = syn_saw(e->syn_oph, dt), o;
    if (e->syn_wave < 0.5f) {
        float ph2 = e->syn_oph + 0.5f;
        if (ph2 >= 1.0f) ph2 -= 1.0f;
        float sq = saw - syn_saw(ph2, dt);
        o = saw + (sq - saw) * (e->syn_wave * 2.0f);
    } else {
        float pw = 0.5f - (e->syn_wave - 0.5f) * 0.8f, ph2 = e->syn_oph + pw;
        if (ph2 >= 1.0f) ph2 -= 1.0f;
        o = saw - syn_saw(ph2, dt);
    }
    e->syn_fenv *= e->syn_fdk;
    float lv = 0.6f + 0.4f * (e->syn_env * 6.0f > 1.0f ? 1.0f : e->syn_env * 6.0f);
    y = syn_ladder(e, o * 0.8f, e->syn_cut * (1.0f + e->syn_ea2 * e->syn_fenv * 8.0f));
    return y * e->syn_kg * lv * e->syn_out;
}

#define CONTROL_COUNT 5
#define OUTPUT_GAIN 0.2964831390f
#include "process.h"
