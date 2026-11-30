// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    px_bq lo_aa[2];
    px_bq lo_sel[3];
    px_bq lo_hp;
    int lo_k;
    float lo_y0;
    float lo_y1;
    float lo_lp;
    float lo_lpk;
    float lo_dry;
    float lo_lvl;
    float lo_g;
    float lo_gk;
    float lo_gn;
    float lo_glp;
    float lo_glk;
    float lo_ax[8][2];
    float lo_ay[8][2];
    float lo_ad;
    float lo_hr;
    float lo_hi;
    float lo_t[6];
    float lo_tk;
    int lo_np;
    float lo_bx[8][2];
    float lo_by[8][2];
    float lo_bd;
    float lo_amp;
    float lo_aatk;
    float lo_arel;
    float lo_c;
    float lo_pr;
    float lo_pi;
    float lo_qr;
    float lo_qi;
    float lo_mt;
    float lo_mb;
    float lo_c1r;
    float lo_c1i;
    float lo_c2r;
    float lo_c2i;
    float lo_pb;
    float lo_qs;
    float lo_rr;
    float lo_ri;
    float lo_env;
    float lo_envs;
    float lo_mbs;
    float lo_bj;
    uint8_t lo_lowest;
    uint8_t lo_src;
    uint8_t lo_one;
    uint8_t initialized, last[5];
} px_engine;

INLINE float lo_fc(int v) { return 80.0f * eb_powf(5.0f, (float)(v < 1 ? 0 : v - 1) * (1.0f / 99.0f)); }

INLINE float lo_ap(float x, float c, float *xh, float *yh)
{
    float y = c * (x + yh[1]) - xh[1];
    xh[1] = xh[0];
    xh[0] = x;
    yh[1] = yh[0];
    yh[0] = y;
    return y;
}

// The selected low band drives a pair of quadrature all-pass chains. Compare the
// tilted and broadband phases, then follow the continuous complex half-angle.
INLINE float lo_fast(px_engine *e, float a, float x0)
{
    float ua = a, ub = a;
    ua = lo_ap(ua, 0.47940087f, e->lo_bx[0], e->lo_by[0]);
    ua = lo_ap(ua, 0.87621849f, e->lo_bx[1], e->lo_by[1]);
    ua = lo_ap(ua, 0.97659759f, e->lo_bx[2], e->lo_by[2]);
    ua = lo_ap(ua, 0.99749926f, e->lo_bx[3], e->lo_by[3]);
    ub = lo_ap(ub, 0.16175850f, e->lo_bx[4], e->lo_by[4]);
    ub = lo_ap(ub, 0.73302893f, e->lo_bx[5], e->lo_by[5]);
    ub = lo_ap(ub, 0.94534970f, e->lo_bx[6], e->lo_by[6]);
    ub = lo_ap(ub, 0.99059916f, e->lo_bx[7], e->lo_by[7]);
    const float bre = ub, bim = e->lo_bd, Pb = bre * bre + bim * bim, A = eb_sqrtf(Pb);
    e->lo_bd = ua;
    e->lo_amp += (A - e->lo_amp) * (A > e->lo_amp ? e->lo_aatk : e->lo_arel);
    {
        const float ax = x0 < 0.0f ? -x0 : x0;
        e->lo_env += (ax - e->lo_env) * (ax > e->lo_env ? e->lo_aatk : e->lo_arel);
        e->lo_envs += (e->lo_env - e->lo_envs) * 0.00181f;
    }
    float t = a;
    for (int i = 0; i < e->lo_np; i++) {
        e->lo_t[i] += (t - e->lo_t[i]) * e->lo_tk;
        t = e->lo_t[i];
    }
    float pa = t, pb = t;
    pa = lo_ap(pa, 0.47940087f, e->lo_ax[0], e->lo_ay[0]);
    pa = lo_ap(pa, 0.87621849f, e->lo_ax[1], e->lo_ay[1]);
    pa = lo_ap(pa, 0.97659759f, e->lo_ax[2], e->lo_ay[2]);
    pa = lo_ap(pa, 0.99749926f, e->lo_ax[3], e->lo_ay[3]);
    pb = lo_ap(pb, 0.16175850f, e->lo_ax[4], e->lo_ay[4]);
    pb = lo_ap(pb, 0.73302893f, e->lo_ax[5], e->lo_ay[5]);
    pb = lo_ap(pb, 0.94534970f, e->lo_ax[6], e->lo_ay[6]);
    pb = lo_ap(pb, 0.99059916f, e->lo_ax[7], e->lo_ay[7]);
    const float re = pb, im = e->lo_ad;
    e->lo_ad = pa;
    const float m2 = re * re + im * im;
    float wr = 0.0f, wi = 0.0f, br = 0.0f, bi = 0.0f;
    if (m2 > 1e-20f) {
        const float n = 1.0f / eb_sqrtf(m2);
        wr = re * n;
        wi = im * n;
    }
    if (Pb > 1e-20f) {
        const float n = 1.0f / A;
        br = bre * n;
        bi = bim * n;
    }
    e->lo_mt += (wi * e->lo_pr - wr * e->lo_pi - e->lo_mt) * 0.02978f;
    e->lo_mb += (bi * e->lo_qr - br * e->lo_qi - e->lo_mb) * 0.02978f;
    e->lo_pr = wr;
    e->lo_pi = wi;
    e->lo_qr = br;
    e->lo_qi = bi;
    e->lo_c1r += (bre * wr + bim * wi - e->lo_c1r) * 0.02978f;
    e->lo_c1i += (bim * wr - bre * wi - e->lo_c1i) * 0.02978f;
    e->lo_c2r += (e->lo_c1r - e->lo_c2r) * 0.02978f;
    e->lo_c2i += (e->lo_c1i - e->lo_c2i) * 0.02978f;
    e->lo_pb += (Pb - e->lo_pb) * 0.02242f;
    e->lo_qs += ((e->lo_c2r * e->lo_c2r + e->lo_c2i * e->lo_c2i) / (e->lo_pb + 1e-24f) - e->lo_qs) * 0.00903f;
    const float q = e->lo_qs;
    {
        if (e->lo_env > 4.0f * e->lo_envs) {
            e->lo_mbs = e->lo_mb;
            e->lo_bj = 0.0f;
        }
        e->lo_mbs += (e->lo_mb - e->lo_mbs) * 0.00452f;
        const float dv = e->lo_mb > e->lo_mbs ? e->lo_mb - e->lo_mbs : e->lo_mbs - e->lo_mb;
        e->lo_bj += (dv - e->lo_bj) * 0.00903f;
        e->lo_one = e->lo_bj < (e->lo_one ? 0.065f : 0.045f) * e->lo_mbs;
    }
    int src;
    if (e->lo_one && e->lo_mb > 0.1459f) {
        const float h2 = e->lo_mb - 2.0f * e->lo_mt;
        src = h2 < 0.05f * e->lo_mb && h2 > -0.05f * e->lo_mb && q > 0.05f;
    } else
        src = q > (e->lo_src ? 0.01f : 0.03f);
    if (e->lo_rr * e->lo_rr + e->lo_ri * e->lo_ri < 0.5f) {
        e->lo_rr = 1.0f;
        e->lo_ri = 0.0f;
    }
    if (src != e->lo_src) {
        const float orr = src ? br : wr, oi = src ? bi : wi, nr = src ? wr : br, ni = src ? wi : bi;
        const float tr = orr * e->lo_rr - oi * e->lo_ri, ti = orr * e->lo_ri + oi * e->lo_rr;
        float rr = tr * nr + ti * ni, ri = ti * nr - tr * ni;
        const float rn = rr * rr + ri * ri;
        if (rn > 1e-6f) {
            const float n = 1.0f / eb_sqrtf(rn);
            rr *= n;
            ri *= n;
        } else {
            rr = 1.0f;
            ri = 0.0f;
        }
        e->lo_rr = rr;
        e->lo_ri = ri;
        e->lo_src = src;
    }
    const float sr_ = src ? wr : br, si_ = src ? wi : bi;
    const float zr = sr_ * e->lo_rr - si_ * e->lo_ri, zi = sr_ * e->lo_ri + si_ * e->lo_rr;
    float hr = e->lo_hr, hi = e->lo_hi;
    if (zr * zr + zi * zi > 0.25f) {
        if (hr * hr + hi * hi < 0.5f) {
            hr = 1.0f;
            hi = 0.0f;
        }
        const float gr = hr + zr * hr + zi * hi, gi = hi + zi * hr - zr * hi;
        const float gn = gr * gr + gi * gi;
        if (gn > 1e-6f) {
            const float n = 1.0f / eb_sqrtf(gn);
            hr = gr * n;
            hi = gi * n;
        }
    }
    e->lo_hr = hr;
    e->lo_hi = hi;
    float amp = e->lo_amp;
    if (e->lo_c > 0.0f) {
        amp *= eb_powf(0.1f / (amp > 0.002f ? amp : 0.002f), e->lo_c);
        if (e->lo_amp < 0.002f) {
            const float x = e->lo_amp * (1.0f / 0.002f);
            amp *= x * x;
        }
        {
            const float r = e->lo_amp / (e->lo_env + 1e-9f), g = (r - 0.08f) * (1.0f / 0.12f);
            amp *= g <= 0.0f ? 0.0f : g >= 1.0f ? 1.0f : g * g * (3.0f - 2.0f * g);
        }
    }
    return amp * hr;
}

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    const float sd = sr / (float)8;
    e->lo_lowest = q[0] < 1;
    const float fc = e->lo_lowest ? 600.0f : lo_fc(q[0]);
    bq_lowpass(&e->lo_aa[0], sr, 700.0f, 0.5412f);
    bq_lowpass(&e->lo_aa[1], sr, 700.0f, 1.3066f);
    for (int i = 0; i < 3; i++)
        bq_lowpass(&e->lo_sel[i], sd, fc, (i == 0 ? 0.5176f : i == 1 ? 0.7071f : 1.9319f));
    bq_highpass(&e->lo_hp, sd, 50.0f, 0.7071f);
    e->lo_lpk = onepole_k(sr, 1.0f / (2.0f * 3.14159265f * 900.0f));
    e->lo_np = e->lo_lowest ? 6 : 4;
    e->lo_tk = onepole_k(sd, 1.0f / (2.0f * 3.14159265f * 60.0f));
    e->lo_aatk = onepole_k(sd, 0.0003f);
    e->lo_arel = onepole_k(sd, 0.025f);
    e->lo_c = 0.9f * f01(q[4]);
    e->lo_lvl = f01(q[1]) * 2.0f;
    e->lo_dry = f01(q[2]);
    {
        float g = f01(q[3]);
        e->lo_g = g;
        e->lo_gk = 1.0f + 24.0f * g;
        e->lo_gn = 0.25f / px_tanh(0.25f * e->lo_gk);
        e->lo_glk = onepole_k(sr, 1.0f / (2.0f * 3.14159265f * 2000.0f));
    }
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    float a = bq_run(&e->lo_aa[1], bq_run(&e->lo_aa[0], x));
    if (++e->lo_k >= 8) {
        e->lo_k = 0;
        const float a0 = a;
        for (int i = 0; i < 3; i++)
            a = bq_run(&e->lo_sel[i], a);
        a = bq_run(&e->lo_hp, a);
        float v = lo_fast(e, a, a0);
        e->lo_y0 = e->lo_y1;
        e->lo_y1 = v;
    }
    float o = e->lo_y0 + (e->lo_y1 - e->lo_y0) * ((float)e->lo_k * (1.0f / (float)8));
    e->lo_lp += (o - e->lo_lp) * e->lo_lpk;
    float oc = e->lo_lp;
    if (e->lo_g > 0.0f) {
        e->lo_glp += (px_tanh(oc * e->lo_gk) * e->lo_gn - e->lo_glp) * e->lo_glk;
        oc += (e->lo_glp - oc) * e->lo_g;
    }
    x = x * e->lo_dry;
    x += oc * e->lo_lvl;

    return x;
}

#define CONTROL_COUNT 5
#define OUTPUT_GAIN 1.0000000000f
#define DRY_SIDE_GAIN e->lo_dry
#include "process.h"
