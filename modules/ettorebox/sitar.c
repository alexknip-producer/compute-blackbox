// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float syn_buf[2048];
    int syn_w;
    float syn_dry;
    float syn_out;
    float syn_env;
    float syn_slow;
    float syn_ea;
    float syn_er;
    float syn_sr2;
    px_bq syn_f[6];
    int syn_nf;
    int syn_cl[6];
    int syn_cp[6];
    int syn_c0[6];
    float syn_cs[6];
    float syn_cfb;
    float syn_cdamp;
    float syn_buzz;
    float syn_sym;
    float px_sit_mu[6];
    uint8_t initialized, last[4];
} px_engine;

INLINE int syn_key_idx(int v)
{
    int i = v * 12 / 101;
    return i < 0 ? 0 : (i > 11 ? 11 : i);
}

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float b = f01(q[1]);
    float c = f01(q[2]);
    float d = f01(q[3]);
    e->syn_dry = 0.0f;
    e->syn_out = 1.0f;
    e->syn_nf = 0;
    e->syn_ea = onepole_k(sr, 0.001f);
    e->syn_er = onepole_k(sr, 0.03f);
    e->syn_sr2 = onepole_k(sr, 0.15f);

    const float root = 261.63f * eb_expf((float)syn_key_idx(q[0]) * 0.05776227f);
    int base = 128;
    for (int i = 0; i < 6; i++) {
        const float fr = root * eb_expf((float)((0xC97420u >> (4 * i)) & 15u) * 0.05776227f);
        const float D = sr / fr - 0.1364f;
        int L = (int)D + 1;
        if (L > 340) L = 340;
        if (L < 8) L = 8;
        e->px_sit_mu[i] = (float)L - D;
        e->syn_cl[i] = L;
        e->syn_c0[i] = base;
        base += L;
        if (e->syn_cp[i] >= L) e->syn_cp[i] = 0;
    }
    e->syn_buzz = b;
    e->syn_sym = c * 0.9f;
    {
        const float t60 = 0.8f + d * 3.2f, L = sr / (root * 1.3348f);
        e->syn_cfb = eb_powf(10.0f, -3.0f * L / (t60 * sr));
    }
    e->syn_cdamp = 0.12f;
    e->syn_ea = onepole_k(sr, 0.0005f);
    e->syn_er = onepole_k(sr, 0.12f);
    e->syn_sr2 = onepole_k(sr, 1.5f);
    bq_highpass(&e->syn_f[0], sr, 110.0f, 0.7f);
    bq_peak(&e->syn_f[1], sr, 1800.0f, 1.2f, 6.0f);
    bq_peak(&e->syn_f[2], sr, 3600.0f, 1.5f, 3.0f);
    bq_lowshelf(&e->syn_f[3], sr, 250.0f, -5.0f);
    bq_lowpass(&e->syn_f[4], sr, 7500.0f, 0.7f);
    bq_bandpass(&e->syn_f[5], sr, 600.0f, 0.5f);
    e->syn_nf = 5;
    e->syn_dry = 0.0f;
    e->syn_out = 0.8f;
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    float y;
    const float a = px_abs(x);
    e->syn_env += (a - e->syn_env) * (a > e->syn_env ? e->syn_ea : e->syn_er);
    e->syn_slow =
        e->syn_env > e->syn_slow ? e->syn_env : e->syn_slow + (e->syn_env - e->syn_slow) * e->syn_sr2;
    float *const ln = e->syn_buf;
    ln[e->syn_w] = x;
    const float u = x / (e->syn_env + 1e-4f), cu = u > 0.0f ? (u > 1.5f ? 1.5f : u) : 0.0f;
    const float rel = e->syn_env / (e->syn_slow + 1e-4f);
    const float dep = e->syn_buzz * 24.0f * (0.35f + 0.65f * rel);
    float pos = (float)e->syn_w - (2.0f + dep * cu * cu);
    if (pos < 0.0f) pos += (float)128;
    y = rd_frac(ln, 128 - 1, pos);
    e->syn_w = (e->syn_w + 1) & (128 - 1);
    for (int i = 0; i < e->syn_nf; i++)
        y = bq_run(&e->syn_f[i], y);
    const float in_s = bq_run(&e->syn_f[5], y) * 0.12f;
    float sum = 0.0f;
    for (int i = 0; i < 6; i++) {
        float *bf = e->syn_buf + e->syn_c0[i];
        const int cp = e->syn_cp[i], cn = cp + 1 < e->syn_cl[i] ? cp + 1 : 0;
        const float r = bf[cp] + (bf[cn] - bf[cp]) * e->px_sit_mu[i];
        e->syn_cs[i] = r + (e->syn_cs[i] - r) * e->syn_cdamp;
        if (e->syn_cs[i] > 4.0f)
            e->syn_cs[i] = 4.0f;
        else if (e->syn_cs[i] < -4.0f)
            e->syn_cs[i] = -4.0f;
        bf[e->syn_cp[i]] = in_s + e->syn_cs[i] * e->syn_cfb;
        if (++e->syn_cp[i] >= e->syn_cl[i]) e->syn_cp[i] = 0;
        sum += r;
    }
    return (y + sum * e->syn_sym) * e->syn_out;
}

#define CONTROL_COUNT 4
#define OUTPUT_GAIN 0.7202777512f
#include "process.h"
