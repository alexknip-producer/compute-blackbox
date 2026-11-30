// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float sfx_lo;
    float sfx_bp;
    float sfx_env;
    float sfx_ff;
    float sfx_prev;
    float sfx_a;
    float sfx_b;
    float sfx_c;
    float sfx_d;
    float sfx_mix;
    float sfx_qd;
    px_bq sfx_f1;
    uint8_t initialized, last[4];
} px_engine;

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    bq_lowpass(&e->sfx_f1, sr, 700.0f, 0.7f);
    e->sfx_c = f01(q[0]);
    e->sfx_qd = 1.0f - f01(q[1]) * 0.85f;
    e->sfx_d = f01(q[2]);
    e->sfx_mix = f01(q[3]);
    e->sfx_a = onepole_k(sr, 0.002f);
    e->sfx_b = onepole_k(sr, 0.15f);
    if (e->sfx_ff == 0.0f) e->sfx_ff = 1.0f;
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    const float sr = 48000.f;
    float a = px_abs(x);
    e->sfx_env += (a - e->sfx_env) * (a > e->sfx_env ? e->sfx_a : e->sfx_b);
    float b = bq_run(&e->sfx_f1, x), h = e->sfx_env * 0.1f;
    if (e->sfx_prev <= 0.0f && b > h) {
        e->sfx_prev = 1.0f;
        e->sfx_ff = -e->sfx_ff;
    } else if (e->sfx_prev > 0.0f && b < -h)
        e->sfx_prev = -1.0f;
    float sq = e->sfx_prev * e->sfx_env, sub = e->sfx_ff * e->sfx_env;
    float s = sq + sub * e->sfx_d;
    float t = e->sfx_env * (2.0f + e->sfx_c * 30.0f);
    if (t > 1.0f) t = 1.0f;
    float f = 2.0f * 3.14159265f * (120.0f + t * t * (300.0f + e->sfx_c * 3500.0f)) / sr;
    float hp = s - e->sfx_lo - e->sfx_qd * e->sfx_bp;
    e->sfx_bp += f * hp;
    e->sfx_lo += f * e->sfx_bp;
    x = x * (1.0f - e->sfx_mix) + e->sfx_lo * 2.0f * e->sfx_mix;
    return x;
}

#define CONTROL_COUNT 4
#define OUTPUT_GAIN 0.6165950019f
#define DRY_SIDE_GAIN (1.f - e->sfx_mix)
#include "process.h"
