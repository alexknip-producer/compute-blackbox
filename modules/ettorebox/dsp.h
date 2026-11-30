// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#pragma once
#include "llfx.h"
_Static_assert(LLFX_SAMPLE_RATE==48000,"EttoreBox LLFX use 48 kHz");
#define INLINE static inline __attribute__((always_inline, unused))
#include "math.h"
typedef struct {
    float b0, b1, b2, a1, a2, z1, z2;
} px_bq;
typedef struct {
    float b0, b1, a1, z;
} px_op;
typedef struct {
    float x[6], y[6];
} px_hb;
INLINE float f01(uint8_t v) { return (float)(v > 100 ? 100 : v) * 0.01f; }

INLINE float px_abs(float x) { return x < 0.0f ? -x : x; }

INLINE float wrap1(float ph)
{
    if (ph >= 1.0f)
        ph -= 1.0f;
    else if (ph < 0.0f)
        ph += 1.0f;
    return ph;
}

INLINE float lfo_tri(float ph) { return 4.0f * px_abs(ph - 0.5f) - 1.0f; }

INLINE float lfo_sin(float ph)
{
    if (ph < 0.5f) return 16.0f * ph * (0.5f - ph);
    ph -= 0.5f;
    return -16.0f * ph * (0.5f - ph);
}

INLINE float sin_hq(float ph)
{
    float y = lfo_sin(ph);
    return 0.225f * (y * px_abs(y) - y) + y;
}

INLINE float px_tanh(float x)
{
    if (x < -3.0f) return -1.0f;
    if (x > 3.0f) return 1.0f;
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

INLINE float onepole_k(float sr, float sec) { return 1.0f - eb_expf(-1.0f / (sec * sr)); }

INLINE float db2lin(float db) { return eb_powf(10.0f, db / 20.0f); }

INLINE void bq_set(px_bq *b, float b0, float b1, float b2, float a0, float a1, float a2)
{
    float z1 = b->z1, z2 = b->z2;
    b->b0 = b0 / a0;
    b->b1 = b1 / a0;
    b->b2 = b2 / a0;
    b->a1 = a1 / a0;
    b->a2 = a2 / a0;
    b->z1 = z1;
    b->z2 = z2;
}

INLINE float clampf_hz(float fs, float f)
{
    if (f > fs * 0.45f) f = fs * 0.45f;
    if (f < 5.0f) f = 5.0f;
    return f;
}

INLINE void bq_lowpass(px_bq *b, float fs, float f, float q)
{
    f = clampf_hz(fs, f);
    float w = 2.0f * 3.14159265f * f / fs, c = eb_cosf(w), s = eb_sinf(w), al = s / (2.0f * q);
    bq_set(b, (1 - c) * 0.5f, 1 - c, (1 - c) * 0.5f, 1 + al, -2 * c, 1 - al);
}

INLINE void bq_highpass(px_bq *b, float fs, float f, float q)
{
    f = clampf_hz(fs, f);
    float w = 2.0f * 3.14159265f * f / fs, c = eb_cosf(w), s = eb_sinf(w), al = s / (2.0f * q);
    bq_set(b, (1 + c) * 0.5f, -(1 + c), (1 + c) * 0.5f, 1 + al, -2 * c, 1 - al);
}

INLINE void bq_bandpass(px_bq *b, float fs, float f, float q)
{
    f = clampf_hz(fs, f);
    float w = 2.0f * 3.14159265f * f / fs, c = eb_cosf(w), s = eb_sinf(w), al = s / (2.0f * q);
    bq_set(b, al, 0, -al, 1 + al, -2 * c, 1 - al);
}

INLINE void bq_peak(px_bq *b, float fs, float f, float q, float db)
{
    f = clampf_hz(fs, f);
    float A = eb_powf(10.0f, db / 40.0f);
    float w = 2.0f * 3.14159265f * f / fs, c = eb_cosf(w), s = eb_sinf(w), al = s / (2.0f * q);
    bq_set(b, 1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
}

INLINE void bq_lowshelf(px_bq *b, float fs, float f, float db)
{
    f = clampf_hz(fs, f);
    float A = eb_powf(10.0f, db / 40.0f);
    float w = 2.0f * 3.14159265f * f / fs, c = eb_cosf(w), s = eb_sinf(w);
    float al = s / 2.0f * 1.4142135f, ap = A + 1, am = A - 1, tsa = 2.0f * eb_sqrtf(A) * al;
    bq_set(b, A * (ap - am * c + tsa), 2 * A * (am - ap * c), A * (ap - am * c - tsa), ap + am * c + tsa,
           -2 * (am + ap * c), ap + am * c - tsa);
}

INLINE void bq_highshelf(px_bq *b, float fs, float f, float db)
{
    f = clampf_hz(fs, f);
    float A = eb_powf(10.0f, db / 40.0f);
    float w = 2.0f * 3.14159265f * f / fs, c = eb_cosf(w), s = eb_sinf(w);
    float al = s / 2.0f * 1.4142135f, ap = A + 1, am = A - 1, tsa = 2.0f * eb_sqrtf(A) * al;
    bq_set(b, A * (ap + am * c + tsa), -2 * A * (am + ap * c), A * (ap + am * c - tsa), ap - am * c + tsa,
           2 * (am - ap * c), ap - am * c - tsa);
}

INLINE void bq_reset(px_bq *b) { b->z1 = b->z2 = 0.0f; }

INLINE float bq_run(px_bq *b, float x)
{
    float y = b->b0 * x + b->z1;
    b->z1 = b->b1 * x - b->a1 * y + b->z2;
    b->z2 = b->b2 * x - b->a2 * y;
    return y;
}

INLINE float tan_pi(float fs, float f)
{
    float w = 3.14159265f * clampf_hz(fs, f) / fs;
    return eb_sinf(w) / eb_cosf(w);
}

INLINE void bq_hp1(px_bq *b, float fs, float f)
{
    float K = tan_pi(fs, f);
    bq_set(b, 1.0f, -1.0f, 0.0f, 1.0f + K, K - 1.0f, 0.0f);
}

INLINE void bq_ident(px_bq *b) { bq_set(b, 1, 0, 0, 1, 0, 0); }

INLINE float opk(float sr, float hz)
{
    float k = 2.0f * 3.14159265f * hz / sr;
    return k > 0.9f ? 0.9f : k;
}

INLINE float wah_heel(float x) { return 280.0f * eb_powf(2.0f, x * 0.8f); }

INLINE float px_exp2(float x)
{
    float s = 1.0f;
    while (x >= 0.5f) {
        x -= 1.0f;
        s *= 2.0f;
    }
    while (x < -0.5f) {
        x += 1.0f;
        s *= 0.5f;
    }
    const float y = x * 0.69314718f;
    return s * (1.0f + y * (1.0f + y * (0.5f + y * (0.16666667f + y * (0.041666667f + y * 0.0083333333f)))));
}

INLINE float hermite(float y0, float y1, float y2, float y3, float f)
{
    float c1 = 0.5f * (y2 - y0), c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2), c2 = y0 - y1 + c1 - c3;
    return ((c3 * f + c2) * f + c1) * f + y1;
}

INLINE float rd_frac(const float *buf, int mask, float pos)
{
    int i = (int)pos;
    float fr = pos - (float)i;
    return buf[i] + (buf[(i + 1) & mask] - buf[i]) * fr;
}

INLINE float rd_herm(const float *buf, int mask, float pos)
{
    int i = (int)pos;
    float f = pos - (float)i;
    return hermite(buf[(i - 1) & mask], buf[i & mask], buf[(i + 1) & mask], buf[(i + 2) & mask], f);
}

INLINE float op_run(px_op *o, float x)
{
    float y = o->b0 * x + o->z;
    o->z = o->b1 * x - o->a1 * y;
    return y;
}

INLINE void op_hp(px_op *o, float fs, float f)
{
    float K = tan_pi(fs, f), n = 1.0f / (1.0f + K);
    o->b0 = n;
    o->b1 = -n;
    o->a1 = (K - 1.0f) * n;
}

INLINE void op_lp(px_op *o, float fs, float f)
{
    float K = tan_pi(fs, f), n = 1.0f / (1.0f + K);
    o->b0 = K * n;
    o->b1 = K * n;
    o->a1 = (K - 1.0f) * n;
}

INLINE int16_t dl_q(float v, float rq)
{
    v = v * 16384.0f + (v >= 0.0f ? rq : -rq);
    if (v > 32767.0f)
        v = 32767.0f;
    else if (v < -32767.0f)
        v = -32767.0f;
    return (int16_t)v;
}
