// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float sfx_lo;
    float sfx_bp;
    float sfx_env;
    float sfx_a;
    float sfx_b;
    float sfx_c;
    float sfx_d;
    float sfx_qd;
    uint8_t initialized, last[4];
} px_engine;

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    e->sfx_c = 1.0f + f01(q[0]) * 15.0f;
    e->sfx_qd = 1.0f - f01(q[1]) * 0.85f;
    e->sfx_d = 800.0f + f01(q[2]) * 2700.0f;
    e->sfx_a = onepole_k(sr, 0.008f);
    e->sfx_b = onepole_k(sr, 0.05f + f01(q[3]) * 0.45f);
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    const float sr = 48000.f;
    float t;

    float a = px_abs(x);
    e->sfx_env += (a - e->sfx_env) * (a > e->sfx_env ? e->sfx_a : e->sfx_b);
    t = e->sfx_env * e->sfx_c;
    if (t > 1.0f) t = 1.0f;
    t = 250.0f + t * t * e->sfx_d;

    float f = 2.0f * 3.14159265f * t / sr;
    float hp = x - e->sfx_lo - e->sfx_qd * e->sfx_bp;
    e->sfx_bp += f * hp;
    e->sfx_lo += f * e->sfx_bp;
    x = e->sfx_bp * 1.6f + e->sfx_lo * 0.15f;
    return x;
}

#define CONTROL_COUNT 4
#define OUTPUT_GAIN 1.8728370830f
#include "process.h"
