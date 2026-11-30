// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float sfx_lo;
    float sfx_bp;
    float sfx_ph;
    float sfx_inc;
    float sfx_b;
    float sfx_c;
    float sfx_d;
    float sfx_qd;
    float last_sync_hz;
    uint8_t initialized, last[4];
} px_engine;

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    e->sfx_inc = llfx_sync_hz(q,0.1f + f01(q[0]) * f01(q[0]) * 7.9f) / sr;
    e->sfx_c = f01(q[1]);
    e->sfx_qd = 1.0f - f01(q[2]) * 0.85f;
    e->sfx_d = f01(q[3]);
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    const float sr = 48000.f;
    float t;

    e->sfx_ph = wrap1(e->sfx_ph + e->sfx_inc);
    float c0 = e->sfx_d;

    t = c0 + e->sfx_c * 0.5f * lfo_sin(e->sfx_ph);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    t = 350.0f + t * t * 1900.0f;

    float f = 2.0f * 3.14159265f * t / sr;
    float hp = x - e->sfx_lo - e->sfx_qd * e->sfx_bp;
    e->sfx_bp += f * hp;
    e->sfx_lo += f * e->sfx_bp;
    x = e->sfx_bp * 1.6f + e->sfx_lo * 0.15f;
    return x;
}

#define CONTROL_COUNT 4
#define OUTPUT_GAIN 1.5031419661f
#include "process.h"
