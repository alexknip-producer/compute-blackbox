// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float syn_dry;
    float syn_out;
    float syn_env;
    float syn_ea;
    float syn_er;
    float syn_kg;
    float syn_ka;
    float syn_kr;
    float syn_thr;
    int syn_key;
    float syn_lfo[3];
    float syn_linc[2];
    px_bq syn_f[6];
    float syn_lad[4];
    float syn_cut;
    float syn_res;
    float syn_ea2;
    float syn_fenv;
    float syn_fdk;
    float syn_sq;
    float syn_pw0;
    float syn_pwd;
    float last_sync_hz;
    uint8_t initialized, last[5];
} px_engine;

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
    float b = f01(q[1]);
    float c = f01(q[2]);
    float d = f01(q[3]);
    float f = f01(q[4]);
    e->syn_dry = 0.0f;
    e->syn_out = 1.0f;
    e->syn_ea = onepole_k(sr, 0.001f);
    e->syn_er = onepole_k(sr, 0.03f);
    e->syn_ea2 = onepole_k(sr, 0.02f);
    e->syn_thr = 0.003f;
    e->syn_ka = onepole_k(sr, 0.003f);
    e->syn_kr = onepole_k(sr, 0.02f);
    e->syn_fdk = eb_expf(-1.0f / (0.35f * sr));
    bq_lowpass(&e->syn_f[0], sr, 600.0f, 0.7f);
    bq_highpass(&e->syn_f[1], sr, 70.0f, 0.7f);
    e->syn_pw0 = (a - 0.5f) * 0.9f;
    e->syn_pwd = 0.35f;
    e->syn_linc[0] = llfx_sync_hz(q,0.1f + b * b * 7.9f) / sr;
    e->syn_cut = 80.0f * eb_powf(100.0f, c);
    e->syn_res = d * 0.9f;
    e->syn_ea2 = 0.3f;
    e->syn_ka = onepole_k(sr, 0.002f);
    e->syn_kr = onepole_k(sr, 0.05f);
    e->syn_dry = 1.0f - f;
    e->syn_out = f * 0.27f;
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    float y;
    float a = px_abs(x);
    e->syn_env += (a - e->syn_env) * (a > e->syn_env ? e->syn_ea : e->syn_er);
    int on = e->syn_key ? (e->syn_env > e->syn_thr * 0.5f) : (e->syn_env > e->syn_thr);
    if (on && !e->syn_key) e->syn_fenv = 1.0f;
    e->syn_key = on;
    e->syn_kg += ((on ? 1.0f : 0.0f) - e->syn_kg) * (on ? e->syn_ka : e->syn_kr);
    if (e->syn_kg < 1e-6f) e->syn_kg = 0.0f;
    float b = bq_run(&e->syn_f[1], bq_run(&e->syn_f[0], x)), ab = px_abs(b);
    e->syn_sq = ab > e->syn_sq ? ab : e->syn_sq * 0.9995f;
    e->syn_lfo[0] = wrap1(e->syn_lfo[0] + e->syn_linc[0]);
    float th = e->syn_sq * (e->syn_pw0 + e->syn_pwd * lfo_sin(e->syn_lfo[0]));
    float sq = b > th ? 1.0f : -1.0f;
    e->syn_fenv *= e->syn_fdk;
    y = syn_ladder(e, sq * 0.7f, e->syn_cut * (1.0f + e->syn_ea2 * e->syn_fenv * 4.0f));
    return y * e->syn_kg * e->syn_out + x * e->syn_dry;
}

#define CONTROL_COUNT 5
#define OUTPUT_GAIN 0.3664375746f
#define DRY_SIDE_GAIN e->syn_dry
#include "process.h"
