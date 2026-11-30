// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float syn_cb[1024];
    int syn_cw;
    float syn_dry;
    float syn_out;
    px_bq syn_f[6];
    int syn_nf;
    float syn_sym;
    uint8_t initialized, last[4];
} px_engine;

INLINE float syn_tap(const px_engine *e, float d)
{
    float pos = (float)e->syn_cw - d;
    if (pos < 0.0f) pos += (float)1024;
    return rd_frac(e->syn_cb, 1024 - 1, pos);
}

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float a = f01(q[0]);
    float b = f01(q[1]);
    float c = f01(q[2]);
    float d = f01(q[3]);
    e->syn_dry = 0.0f;
    e->syn_out = 1.0f;
    e->syn_nf = 0;
    float fb = 135.0f - a * 45.0f;
    bq_highpass(&e->syn_f[0], sr, 70.0f, 0.7f);
    bq_peak(&e->syn_f[1], sr, fb, 1.3f, 2.0f + b * 8.0f);
    bq_peak(&e->syn_f[2], sr, 230.0f, 1.2f, 2.5f);
    bq_peak(&e->syn_f[3], sr, 480.0f, 1.0f, -5.0f);
    bq_peak(&e->syn_f[4], sr, 3200.0f, 1.0f, -4.0f);
    bq_highshelf(&e->syn_f[5], sr, 5000.0f, -2.0f + c * 12.0f);
    e->syn_nf = 6;
    e->syn_dry = 0.0f;
    e->syn_out = 0.67f;
    e->syn_sym = d * 0.35f;
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    float y;
    y = x;
    for (int i = 0; i < e->syn_nf; i++)
        y = bq_run(&e->syn_f[i], y);
    e->syn_cb[e->syn_cw] = y;
    float r = syn_tap(e, 0.0031f * 48000.f) * 0.6f - syn_tap(e, 0.0053f * 48000.f) * 0.45f +
              syn_tap(e, 0.0079f * 48000.f) * 0.35f - syn_tap(e, 0.0112f * 48000.f) * 0.25f;
    if (++e->syn_cw >= 1024) e->syn_cw = 0;
    return (y + r * e->syn_sym) * e->syn_out * 1.8f;
}

#define CONTROL_COUNT 4
#define OUTPUT_GAIN 0.6508786108f
#include "process.h"
