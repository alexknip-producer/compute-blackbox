// SPDX-License-Identifier: GPL-3.0-only
// Pitschmaschine px_dsp.c, rc_delay / DIGITAL dly_loop. At 48 kHz each
// pair of frames advances one 24 kHz wet line. px_side restores the stereo return.
#include "llfx.h"
#include "side.h"

enum { LINE = 48000 + 4 };
typedef struct {
    float lp1, lp2, hp1, hp2, previous, held, envelope;
    int16_t ring[LINE];
} Channel;
typedef struct {
    Channel channel;
    DelaySide side;
#if LLFX_WET_FRAMES
    unsigned valid;
#endif
    unsigned write, tone;
    float length, b0, a1, a2;
} Delay;
_Static_assert(sizeof(Delay) <= 97164, "LLFX state too small");

static inline unsigned wrap(int pos)
{
    return pos < 0 ? pos + LINE : pos >= LINE ? pos - LINE : pos;
}

static inline float tap(const int16_t *ring, int pos, float f
#if LLFX_WET_FRAMES
                        , int history
#endif
                        )
{
    float a = ring[wrap(pos - 1)], b = ring[wrap(pos)];
    float c = ring[wrap(pos + 1)], d = ring[wrap(pos + 2)];
#if LLFX_WET_FRAMES
    // After a skipped send, stale samples are inaccessible until overwritten.
    // history is the number of valid ticks beyond the requested integer tap.
    if (history < 2) {
        if (history < -1) return 0;
        a = 0;
        if (history < 1) b = 0;
        if (history < 0) c = 0;
    }
#endif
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
#if LLFX_WET_FRAMES
    if (p[16]) {
        s->length = 0;
        s->valid = s->write = 0;
        Channel *c = &s->channel;
        c->lp1 = c->lp2 = c->hp1 = c->hp2 = 0;
        c->held = c->previous = c->envelope = 0;
        s->side.cursor = s->side.filled = 0;
    }
#endif
    float target = (p[0] + 256u*p[1]) * 24.f;
#if LLFX_HOST_CONTROLS
    // The ring runs at 24 kHz. Compute once per wet block.
    unsigned sync=p[8]&7;
    if (sync) {
        float quarter=1440000.f/llfx_master_bpm(p);
        target=sync==1 ? quarter : sync==2 ? quarter*.5f : sync==3 ? quarter*.75f : quarter*(1.f/3.f);
    }
#endif
    float feedback = p[2]*.0095f;
#if LLFX_HOST_CONTROLS && LLFX_WET_FRAMES
    const float mix = 8388608.f; // normalized stereo return for the host faders
#else
    float mix = p[4]*(8388608.f*.01f);
#endif
    if (!s->length || s->tone != p[6]) tone_filter(s, p[6]);
    if (!s->length) s->length = target;
    for (unsigned i = 0; i < frames; i += 2, pcm += 4) {
        float length = s->length + (target-s->length)*.0008f;
        if (length == s->length) length = target;
        s->length = length;
        int whole = (int)length, pos = (int)s->write - whole - 1;
        float fraction = 1.f - (length-whole);
        Channel *c = &s->channel;
        float input = (llfx_mono(pcm) + llfx_mono(pcm+2))*(.5f/8388608.f);
#if LLFX_WET_FRAMES
        int history = (int)s->valid-whole;
        float d = tap(c->ring, pos, fraction, history);
        // The mailbox adds two full-rate blocks. Only advance the
        // audible tap (one block in 24 kHz ticks); keep feedback spacing.
        float audible = tap(c->ring, pos+LLFX_WET_FRAMES, fraction, history+LLFX_WET_FRAMES);
#else
        float d = tap(c->ring, pos, fraction);
        float audible = d;
#endif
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
        float wet = 1.15f*audible - .15f*c->previous;
        float first = mix*c->held, second = .5f*mix*(c->held+wet);
        float side0 = delay_side(&s->side, first), side1 = delay_side(&s->side, second);
#if LLFX_WET_FRAMES
        pcm[0] = sample(first + side0);
        pcm[1] = sample(first - side0);
        pcm[2] = sample(second + side1);
        pcm[3] = sample(second - side1);
#else
        pcm[0] = sample(pcm[0] + (first + side0));
        pcm[1] = sample(pcm[1] + (first - side0));
        pcm[2] = sample(pcm[2] + (second + side1));
        pcm[3] = sample(pcm[3] + (second - side1));
#endif
        c->previous = audible;
        c->held = wet;
#if LLFX_WET_FRAMES
        if (s->valid < LINE) ++s->valid;
#endif
        if (++s->write == LINE) s->write = 0;
    }
}
