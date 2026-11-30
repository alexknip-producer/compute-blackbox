// SPDX-License-Identifier: GPL-3.0-or-later
// Pitschmaschine reverse grains, one 24 kHz tick for each stereo frame pair.
#include "dsp.h"

enum { LINE = 2 * 24000 }; // a backwards head can reach two full windows back
typedef struct {
    Filter lp, hp;
    float previous, held, envelope;
} Channel;
typedef struct {
    int16_t ring[LINE][2];
    Channel channel[2];
    unsigned write, start, count;
    float length;
} Reverse;
_Static_assert(sizeof(Reverse) == 192072, "manifest state size");

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Reverse *s = state;
    float target = control(p, 0) * 24.f;
    float feedback = p[2] * .0095f, mix = p[4] * .01f;
    if (!s->length) s->length = target;
    const Poles lp = {0.567116369f, 0.939629166f, 0.328836310f};  // 9 kHz
    const Poles hp = {0.988843969f, -1.977565939f, 0.977809937f}; // 60 Hz
    for (unsigned i = 0; i < frames; i += 2, pcm += 4) {
        float next = s->length + .0008f * (target - s->length);
        s->length = next == s->length ? target : next;
        unsigned n = (unsigned)s->length;
        if (s->count >= n) {
            s->count = 0;
            s->start = s->write;
        }
        int tap = (int)s->start - 1 - (int)s->count;
        if (tap < 0) tap += LINE;
        unsigned edge = n - s->count;
        if (edge > s->count) edge = s->count;
        float gain = edge >= 240 ? 1.f : edge * (1.f / 240.f);
        for (unsigned ch = 0; ch < 2; ++ch) {
            Channel *c = s->channel + ch;
            float wet = s->ring[tap][ch] * gain; // work in Q14 ring units
            float loop = filter(&c->hp, hp, filter(&c->lp, lp, wet, 2.f), -2.f);
            float v = (pcm[ch] + pcm[2 + ch]) * (1.f / 1024.f) + feedback * loop;
            float mag = __builtin_fabsf(v);
            c->envelope = mag > c->envelope ? mag : c->envelope * .9999f;
            if (c->envelope >= 3.2768f) v += v >= 0 ? .5f : -.5f;
            s->ring[s->write][ch] = (int16_t)(v > 32767.f ? 32767.f : v < -32767.f ? -32767.f : v);
            float out = (1.15f * wet - .15f * c->previous) * 512.f;
            pcm[ch] = pcm24(pcm[ch] + mix * c->held);
            pcm[2 + ch] = pcm24(pcm[2 + ch] + .5f * mix * (c->held + out));
            c->previous = wet;
            c->held = out;
        }
        ++s->count;
        if (++s->write == LINE) s->write = 0;
    }
}
