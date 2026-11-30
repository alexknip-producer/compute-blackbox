// SPDX-License-Identifier: GPL-3.0-only
// Pitschmaschine px_dsp.c, rc_delay / DIGITAL dly_loop. At 48 kHz each
// stereo pair advances two independent 24 kHz lines. Dry stays at unity.
#include "llfx.h"

enum { LINE = 48000 + 4 };
typedef struct {
    float lp1, lp2, hp1, hp2, previous, held, envelope;
    int16_t ring[LINE];
} Channel;
typedef struct {
    Channel ch[2];
    unsigned write, tone;
    float length, b0, a1, a2;
} Delay;
_Static_assert(sizeof(Delay) <= 192128, "LLFX state too small");

static inline unsigned wrap(int pos)
{
    return pos < 0 ? pos + LINE : pos >= LINE ? pos - LINE : pos;
}

static inline float tap(const int16_t *ring, int pos, float f)
{
    float a = ring[wrap(pos - 1)], b = ring[wrap(pos)];
    float c = ring[wrap(pos + 1)], d = ring[wrap(pos + 2)];
    float slope = 0.5f * (c - a);
    return (b + f * (slope + f * (a - 2.5f*b + 2*c - 0.5f*d +
           f * (1.5f*(b-c) + 0.5f*(d-a))))) * (1.f/16384.f);
}

static inline void tone_filter(Delay *s, unsigned tone)
{
    float hz = 3000.f + 130.f*tone;
    if (hz > 10800.f) hz = 10800.f;
    float w = hz * (6.28318530718f / 24000.f);
    // Fold into [0, pi/2] before evaluating sin and cos. No libm imports.
    float x = w > 1.570796327f ? 3.141592654f - w : w;
    float z = x*x;
    float sn = x*(1.f + z*(-1.f/6 + z*(1.f/120 + z*(-1.f/5040 + z/362880))));
    float cs = 1.f + z*(-.5f + z*(1.f/24 + z*(-1.f/720 + z*(1.f/40320 - z/3628800))));
    if (w > 1.570796327f) cs = -cs;
    float inv = 1.f/(1.f + sn/1.4f);
    s->b0 = .5f*(1.f-cs)*inv;
    s->a1 = -2.f*cs*inv;
    s->a2 = (1.f-sn/1.4f)*inv;
    s->tone = tone;
}

static inline int32_t sample(float v)
{
    if (v >= 8388607.f) return 8388607;
    if (v <= -8388608.f) return -8388608;
    return (int32_t)v;
}

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Delay *s = state;
    float target = (p[0] + 256u*p[1]) * 24.f;
    float feedback = p[2]*.0095f, mix = p[4]*(8388608.f*.01f);
    if (!s->length || s->tone != p[6]) tone_filter(s, p[6]);
    if (!s->length) s->length = target;
    for (unsigned i = 0; i < frames; i += 2, pcm += 4) {
        float length = s->length + (target-s->length)*.0008f;
        if (length == s->length) length = target;
        s->length = length;
        int whole = (int)length, pos = (int)s->write - whole - 1;
        float fraction = 1.f - (length-whole);
        for (unsigned j = 0; j < 2; ++j) {
            Channel *c = &s->ch[j];
            float input = (pcm[j] + pcm[2+j])*(.5f/8388608.f);
            float d = tap(c->ring, pos, fraction);
            float lp = s->b0*d + c->lp1;
            c->lp1 = 2*s->b0*d - s->a1*lp + c->lp2;
            c->lp2 = s->b0*d - s->a2*lp;
            // RBJ high-pass at 40 Hz, Q=.7, fs=24 kHz.
            float hp = .9925485f*lp + c->hp1;
            c->hp1 = -1.985097f*lp + 1.9850425f*hp + c->hp2;
            c->hp2 = .9925485f*lp - .9851514f*hp;
            float v = input + hp*feedback, mag = __builtin_fabsf(v);
            c->envelope = mag > c->envelope ? mag : c->envelope*.9999f;
            float round = c->envelope < .0002f ? 0.f : .5f;
            float q = v*16384.f + (v >= 0 ? round : -round);
            c->ring[s->write] = (int16_t)(q > 32767 ? 32767 : q < -32767 ? -32767 : q);
            float wet = 1.15f*d - .15f*c->previous;
            pcm[j] = sample(pcm[j] + mix*c->held);
            pcm[2+j] = sample(pcm[2+j] + .5f*mix*(c->held+wet));
            c->previous = d;
            c->held = wet;
        }
        if (++s->write == LINE) s->write = 0;
    }
}
