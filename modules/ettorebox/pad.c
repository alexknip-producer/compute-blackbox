// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    int16_t syn_pad[2 * 2048];
    int16_t syn_pad2[2 * 1024];
    float syn_dry;
    uint32_t syn_rnd;
    uint32_t pad_press;
    uint32_t pad_stop;
    uint32_t pad_seen_p;
    uint32_t pad_seen_s;
    int pad_k;
    int pad_cap;
    int pad_capr;
    int pad_wait;
    int pad_skip;
    int pad_act;
    float pad_g[3];
    float pad_gt[3];
    float pad_rk[3];
    float pad_ka;
    float pad_kr;
    float pad_kf;
    float pad_env;
    float pad_slow;
    float pad_mot;
    float pad_mix;
    int pad_attp;
    float pad_gp[3][2];
    float pad_gi[3][2];
    float pad_gt0[3][2];
    px_bq pad_aa[2];
    px_bq pad_tone[2];
    float pad_y0;
    float pad_y1;
    float px_pad_ref[48];
    float capture_sum, bucket[8], mean;
    int normalizing, normalized;
    uint8_t initialized, last[5];
} px_engine;

INLINE float pad_tone_hz(float x) { return 300.0f * eb_powf(8.0f, x); }

INLINE float pad_att_s(float x) { return 0.1f + x * x * 5.9f; }

INLINE float pad_rel_s(float x) { return 0.2f + x * x * 9.8f; }

INLINE int16_t *pad_slice(px_engine *e, int r) { return r < 2 ? e->syn_pad + r * 2048 : e->syn_pad2; }

// Compute the eight RMS values during capture. Playback can start immediately:
// any tap still awaiting the background sweep is normalized on read.
INLINE int16_t normalized_sample(px_engine *e, const int16_t *sl, int r, int i)
{
    if (r != e->normalizing || i < e->normalized) return sl[i];
    float pos = (i + .5f) / 256.f - .5f;
    if (pos < 0.f) pos = 0.f;
    if (pos > 7.f) pos = 7.f;
    int b = (int)pos;
    if (b > 6) b = 6;
    float gain = e->mean / (e->bucket[b] + (e->bucket[b + 1] - e->bucket[b]) * (pos - b));
    if (gain > 2.f) gain = 2.f;
    if (gain < .5f) gain = .5f;
    float v = sl[i] * gain;
    return (int16_t)(v > 32767.f ? 32767.f : v < -32767.f ? -32767.f : v);
}

INLINE float pad_rand(px_engine *e)
{
    e->syn_rnd = e->syn_rnd * 1664525u + 1013904223u;
    return (float)(e->syn_rnd >> 9) * (1.0f / 8388608.0f);
}

INLINE void pad_grain_new(px_engine *e, int r, int g)
{
    const int16_t *sl = pad_slice(e, r);
    const int hi = 2048 - (int)(882 * 1.01f) - 3;
    e->pad_gi[r][g] = 1.0f + e->pad_mot * (2.0f * pad_rand(e) - 1.0f);
    int lead = -1;
    float bw = 0.0f;
    for (int i = 0; i < 2; i++) {
        if (i == g) continue;
        const float w = lfo_sin(e->pad_gt0[r][i] * 0.5f);
        if (w * w > bw) {
            bw = w * w;
            lead = i;
        }
    }
    int base = (int)(pad_rand(e) * (float)(hi - 24 * 8 - 4));
    if (lead < 0 || bw < 0.25f) {
        e->pad_gp[r][g] = (float)base;
        return;
    }
    float *const ref = e->px_pad_ref;
    const float lp = e->pad_gp[r][lead] + e->pad_gt0[r][lead] * (float)882 * e->pad_gi[r][lead];
    for (int j = 0; j < 48; j++) {
        int i0 = (int)(lp + (float)j * e->pad_gi[r][lead]);
        ref[j] = (float)normalized_sample(e, sl, r, i0 < 2048 - 1 ? i0 : 2048 - 1);
    }
    int best = base;
    float bc = -1e30f;
    for (int pass = 0; pass < 2; pass++) {
        const int lo = pass ? best - 4 : base, n = pass ? 9 : 24, st = pass ? 1 : 8;
        int b2 = best;
        for (int k = 0; k < n; k++) {
            const int c0 = lo + k * st;
            if (c0 < 0 || c0 > hi) continue;
            float acc = 0.0f, en = 1.0f;
            for (int j = 0; j < 48; j += 2) {
                const float v = (float)normalized_sample(e, sl, r, c0 + j);
                acc += v * ref[j];
                en += v * v;
            }
            acc /= eb_sqrtf(en);
            if (acc > bc) {
                bc = acc;
                b2 = c0;
            }
        }
        best = b2;
    }
    e->pad_gp[r][g] = (float)best;
}

INLINE void pad_step(px_engine *e, float a)
{
    const uint32_t pp = e->pad_press, ps = e->pad_stop;
    if (ps != e->pad_seen_s) {
        e->pad_seen_s = ps;
        for (int r = 0; r < 3; r++) {
            e->pad_gt[r] = 0.0f;
            e->pad_rk[r] = e->pad_kr;
        }
        e->pad_capr = -1;
    }
    if (pp != e->pad_seen_p) {
        e->pad_seen_p = pp;
        if (e->pad_capr < 0) {
            int r = -1;
            for (int i = 0; i < 3; i++)
                if (i != e->pad_act && (r < 0 || e->pad_g[i] < e->pad_g[r])) r = i;
            e->pad_capr = r;
            e->pad_gt[r] = 0.0f;
            e->pad_rk[r] = e->pad_kf;
        }
        e->pad_wait = 1;
        e->pad_cap = 0;
        e->pad_skip = 0;
    }
    {
        const float m = a < 0.0f ? -a : a;
        e->pad_env = m > e->pad_env ? m : e->pad_env + (m - e->pad_env) * 0.006f;
        e->pad_slow += (e->pad_env - e->pad_slow) * 0.0006f;
    }
    const int att = e->pad_env > 1.8f * e->pad_slow + 0.01f, edge = att && !e->pad_attp;
    e->pad_attp = att;
    if (e->pad_capr >= 0) {
        const int r = e->pad_capr;
        if (e->pad_wait) {
            if (e->pad_g[r] < 1e-4f) {
                e->pad_g[r] = 0.0f;
                e->pad_wait = 0;
            }
        } else if (edge && e->pad_cap < 2048 / 2) {
            e->pad_cap = 0;
            e->pad_skip = 441;
        } else if (e->pad_skip > 0)
            e->pad_skip--;
        else {
            float v = a * 16384.0f;
            v = v > 32767.0f ? 32767.0f : v < -32767.0f ? -32767.0f : v;
            int16_t sample = (int16_t)v;
            int bin = e->pad_cap / 256;
            if (!(e->pad_cap & 255)) e->capture_sum = 0.f;
            e->capture_sum += (float)sample * (float)sample;
            if ((e->pad_cap & 255) == 255) e->bucket[bin] = e->capture_sum;
            pad_slice(e, r)[e->pad_cap++] = sample;
            if (e->pad_cap >= 2048) {
                e->mean = 0.f;
                for (int bin = 0; bin < 8; ++bin) {
                    e->bucket[bin] = eb_sqrtf(e->bucket[bin] / 256.f) + 1.f;
                    e->mean += e->bucket[bin] * .125f;
                }
                e->normalizing = r;
                e->normalized = 0;
                if (e->pad_act >= 0) {
                    e->pad_gt[e->pad_act] = 0.0f;
                    e->pad_rk[e->pad_act] = e->pad_ka;
                }
                e->pad_act = r;
                e->pad_gt[r] = 1.0f;
                e->pad_rk[r] = e->pad_ka;
                e->pad_capr = -1;
                for (int g = 0; g < 2; g++) {
                    e->pad_gt0[r][g] = (float)g / (float)2;
                    pad_grain_new(e, r, g);
                }
            }
        }
    }
    float y = 0.0f;
    for (int r = 0; r < 3; r++) {
        e->pad_g[r] += (e->pad_gt[r] - e->pad_g[r]) * e->pad_rk[r];
        if (e->pad_gt[r] == 0.0f && e->pad_g[r] < 1e-5f) e->pad_g[r] = 0.0f;
        if (e->pad_g[r] == 0.0f || r == e->pad_capr) continue;
        const int16_t *sl = pad_slice(e, r);
        float acc = 0.0f;
        for (int g = 0; g < 2; g++) {
            float t = e->pad_gt0[r][g];
            const float pos = e->pad_gp[r][g] + t * (float)882 * e->pad_gi[r][g];
            const int i0 = (int)pos;
            const float fr = pos - (float)i0, s = lfo_sin(t * 0.5f);
            float a0 = normalized_sample(e, sl, r, i0);
            acc += (a0 + (normalized_sample(e, sl, r, i0 + 1) - a0) * fr) * s * s;
            t += 1.0f / (float)882;
            if (t >= 1.0f) {
                t -= 1.0f;
                pad_grain_new(e, r, g);
            }
            e->pad_gt0[r][g] = t;
        }
        y += acc * e->pad_g[r];
    }
    e->pad_y0 = e->pad_y1;
    e->pad_y1 = y * (2.0f / (float)2 / 16384.0f);
}

INLINE float pad_run(px_engine *e, float x)
{
    if (e->normalizing >= 0) {
        int16_t *slice = pad_slice(e, e->normalizing);
        for (int j = 0; j < 16; ++j) {
            int i = e->normalized;
            slice[i] = normalized_sample(e, slice, e->normalizing, i);
            ++e->normalized;
        }
        if (e->normalized == 2048) e->normalizing = -1;
    }
    const float a = bq_run(&e->pad_aa[1], bq_run(&e->pad_aa[0], x));
    if (++e->pad_k >= 8) {
        e->pad_k = 0;
        pad_step(e, a);
    }
    float o = e->pad_y0 + (e->pad_y1 - e->pad_y0) * ((float)e->pad_k * (1.0f / (float)8));
    o = bq_run(&e->pad_tone[1], bq_run(&e->pad_tone[0], o));
    return x + o * e->pad_mix;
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
    const float sd = sr / (float)8;
    bq_lowpass(&e->pad_aa[0], sr, 2200.0f, 0.5412f);
    bq_lowpass(&e->pad_aa[1], sr, 2200.0f, 1.3066f);
    const float fc = pad_tone_hz(c);
    bq_lowpass(&e->pad_tone[0], sr, fc, 0.5412f);
    bq_lowpass(&e->pad_tone[1], sr, fc, 1.3066f);
    e->pad_ka = onepole_k(sd, pad_att_s(a) / 3.0f);
    e->pad_kr = onepole_k(sd, pad_rel_s(b) / 3.0f);
    e->pad_kf = onepole_k(sd, 0.01f);
    e->pad_mot = d * 0.0087f;
    e->pad_mix = f * 2.0f * 1.05f;
    e->syn_dry = 1.0f;
}

INLINE float process_sample(px_engine *e, float x, float *side) { return pad_run(e, x); }

#define CONTROL_COUNT 5
#define OUTPUT_GAIN 1.0000000000f
INLINE void initialize(px_engine *e, const uint8_t *q)
{
    e->normalizing = e->pad_act = e->pad_capr = -1;
    for (int r = 0; r < 3; ++r)
        e->pad_gt0[r][1] = 0.5f;
    e->pad_seen_p = llfx_foot_presses(q, LLFX_FOOT_UP);
    e->pad_seen_s = e->pad_seen_p;
}
#define INDEPENDENT_HOLD 1
#define INITIALIZE initialize
INLINE void before_block(px_engine *e, const uint8_t *q)
{
    unsigned held=(q[5]&1) && llfx_foot_held(q,LLFX_FOOT_UP);
    unsigned presses=llfx_foot_presses(q,LLFX_FOOT_UP);
    if (!held) e->pad_seen_p=presses;
    e->pad_press=presses;
    // The rising edge captures. The falling edge releases captured voices.
    e->pad_stop=(uint8_t)(presses-held);
}
#define BEFORE_BLOCK before_block
#define DRY_SIDE_GAIN 1.f
#include "process.h"
