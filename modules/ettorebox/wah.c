// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float sfx_lo;
    float sfx_bp;
    float sfx_ph;
    float sfx_inc;
    float sfx_c;
    float sfx_d;
    float sfx_mix;
    float sfx_qd;
    uint8_t initialized, last[4];
} px_engine;

INLINE void configure(px_engine *e, const uint8_t *q)
{
    e->sfx_d = f01(q[0]);
    e->sfx_qd = 1.0f / (2.0f + f01(q[1]) * 8.0f);
    e->sfx_c = wah_heel(f01(q[2]));
    e->sfx_inc = 2.65f;
    e->sfx_mix =
        db2lin((f01(q[3]) - 0.5f) * 24.0f) * eb_powf((2.0f + f01(q[1]) * 8.0f) * (1.0f / 6.0f), 0.45f);
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    const float sr = 48000.f;
    e->sfx_ph += (e->sfx_d - e->sfx_ph) * (1.0f / 720.0f);
    const float w = 3.14159265f * e->sfx_c * px_exp2(e->sfx_ph * e->sfx_inc) / sr;
    const float f = 2.0f * w * (1.0f - w * w * (1.0f / 6.0f));
    const float hp = x - e->sfx_lo - e->sfx_qd * e->sfx_bp;
    e->sfx_bp += f * hp;
    e->sfx_lo += f * e->sfx_bp;
    const float u = e->sfx_ph > 0.45f ? (e->sfx_ph - 0.45f) * 1.8181818f : 0.0f;
    x = (e->sfx_bp * e->sfx_qd * 2.0f + e->sfx_lo * 0.25f) * e->sfx_mix * px_exp2(-1.2457f * u * u);
    return x;
}

#define CONTROL_COUNT 4
#define OUTPUT_GAIN 3.2734069488f
#include "process.h"
