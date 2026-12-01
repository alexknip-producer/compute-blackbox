// SPDX-License-Identifier: GPL-3.0-or-later
// Pitschmaschine reverse grains, one 24 kHz tick for each stereo frame pair.
#include "dsp.h"
#include "levels.h"
#include "../digital-delay/side.h"

enum { LINE = 2 * 24000 }; // a backwards head can reach two full windows back
typedef struct {
    Filter lp, hp;
    float previous, held, envelope;
} Channel;
typedef struct {
    int16_t ring[LINE];
    Channel channel;
    DelaySide side;
    unsigned write, start, count, valid;
    float length;
    LlfxLevels levels;
} Reverse;
_Static_assert(sizeof(Reverse) == 97180, "manifest state size");

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Reverse *s = state;
    if (p[16]) {
        s->write=s->start=s->count=s->valid=0;
        s->length=0.f;
        s->channel.lp.z1=s->channel.lp.z2=s->channel.hp.z1=s->channel.hp.z2=0.f;
        s->channel.previous=s->channel.held=s->channel.envelope=0.f;
        s->side.cursor=s->side.filled=0;
    }
    float target = llfx_sync_frames(p,control(p,0)*48.f)*.5f;
    if (target>LINE/2) target=LINE/2;
    float feedback = p[2] * .0095f;
    llfx_levels_set(&s->levels,p[6],p[4]);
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
        Channel *c = &s->channel;
        float wet = 0.f;
        if (s->valid==LINE) wet=s->ring[tap]*gain;
        else {
            int age=(int)s->write-tap;
            if (age<=0) age+=LINE;
            if ((unsigned)age<=s->valid) wet=s->ring[tap]*gain;
            ++s->valid;
        } // work in Q14 ring units
        float loop = filter(&c->hp, hp, filter(&c->lp, lp, wet, 2.f), -2.f);
        float v = (llfx_mono(pcm) + llfx_mono(pcm+2)) * (1.f / 1024.f) + feedback * loop;
        float mag = __builtin_fabsf(v);
        c->envelope = mag > c->envelope ? mag : c->envelope * .9999f;
        if (c->envelope >= 3.2768f) v += v >= 0 ? .5f : -.5f;
        s->ring[s->write] = (int16_t)(v > 32767.f ? 32767.f : v < -32767.f ? -32767.f : v);
        float out = (1.15f * wet - .15f * c->previous) * 512.f;
        float first = c->held, second = .5f*(c->held+out);
        float side0 = delay_side(&s->side, first), side1 = delay_side(&s->side, second);
        llfx_levels_tick(&s->levels);
        pcm[0] = pcm24(s->levels.dry*pcm[0] + s->levels.wet*(first + side0));
        pcm[1] = pcm24(s->levels.dry*pcm[1] + s->levels.wet*(first - side0));
        llfx_levels_tick(&s->levels);
        pcm[2] = pcm24(s->levels.dry*pcm[2] + s->levels.wet*(second + side1));
        pcm[3] = pcm24(s->levels.dry*pcm[3] + s->levels.wet*(second - side1));
        c->previous = wet;
        c->held = out;
        ++s->count;
        if (++s->write == LINE) s->write = 0;
    }
}
