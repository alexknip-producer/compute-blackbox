// SPDX-License-Identifier: GPL-3.0-or-later
// Church Organ from Pitschmaschine 049b8bb, rc_syn and syn_organ_run.
#define GRAIN_RING 2048
#define GRAIN_OFFSET 512
#define GRAIN_CORR 64
#define GRAIN_RESET 0
#include "grains.h"

enum { CELESTE = 512 };
typedef struct {
    History input;
    Grain rank[3]; // 16', 4', 2' share the levelled guitar history.
    float celeste[CELESTE], low;
    float envelope, slow, key_gain, phase;
    unsigned key, write;
} ChurchOrgan;
_Static_assert(sizeof(ChurchOrgan) == 10432, "manifest state size");
// The furthest playback head reads 3 + width + alignment + one interpolation tap.
_Static_assert(3 + 1524 + GRAIN_OFFSET + 1 < GRAIN_RING, "grain history too short");

INLINE float pipe_clip(float x)
{
    if (x > 3.f) return 1.f;
    if (x < -3.f) return -1.f;
    float sq = x * x;
    return x * (27.f + sq) / (27.f + 9.f * sq);
}

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    ChurchOrgan *s = state;
    History *h = &s->input;
    // Original drawbar balance, including the 8' fundamental in the normalization.
    float norm = 1.f / (35.f + p[0] + p[2] + p[4] + p[6]);
    float level[3] = {1.3f * p[0] * norm, p[4] * norm, .8f * p[6] * norm};
    float fundamental = p[2] * norm, dry = .01f * p[8];
    s->rank[0].width = 1400.f * (48000.f / 44100.f);
    s->rank[0].inc = .5f / (1400.f * (48000.f / 44100.f));
    s->rank[1].width = 1000.f * (48000.f / 44100.f);
    s->rank[1].inc = -1.f / (1000.f * (48000.f / 44100.f));
    s->rank[2].width = 800.f * (48000.f / 44100.f);
    s->rank[2].inc = -3.f / (800.f * (48000.f / 44100.f));

    for (unsigned i = 0; i < frames; ++i, pcm += 2) {
        float input = llfx_mono(pcm);
        float peak = __builtin_fabsf(input) * (1.f / 8388608.f);
        s->envelope += (peak - s->envelope) * (peak > s->envelope ? .020617819f : .0006942034f);
        s->slow += (s->envelope - s->slow) * (s->envelope > s->slow ? .020617819f : .0001388792f);
        s->key = s->envelope > (s->key ? .0015f : .003f);
        s->key_gain += ((float)s->key - s->key_gain) * (s->key ? .00034716195f : .000046295225f);
        if (s->key_gain < 1.e-6f) s->key_gain = 0.f;
        float gain = .25f / (s->slow + .004f);
        if (gain > 12.f) gain = 12.f;
        gain *= 1.f / 8388608.f;

        float x = input * gain;
        h->ring[h->write] = x;
        s->low += (6.28318531f * 2200.f / 48000.f) * (x - s->low);
        float pipes = fundamental * s->low;
        for (unsigned j = 0; j < 3; ++j) {
            if (level[j] == 0.f) continue;
            Heads heads = advance_heads(&s->rank[j], h);
            pipes += level[j] * grain_output(h, heads);
        }
        h->write = (h->write + 1) & MASK;
        s->phase = wrap1(s->phase + (.4f / 48000.f));
        float delay = 384.f + 28.8f * lfo_sin(s->phase);
        unsigned n = (unsigned)delay, a = (s->write - n) & (CELESTE - 1), b = (a - 1) & (CELESTE - 1);
        float frac = delay - n;
        s->celeste[s->write] = pipes;
        float tap = s->celeste[a] + frac * (s->celeste[b] - s->celeste[a]);
        float wet = pipe_clip((pipes + tap) * (.6f * 1.3f)) * (.77f * 1.1f * 1.5848932f) * s->key_gain;
        pcm[0] = pcm24(wet * 8388608.f + dry * pcm[0]);
        pcm[1] = pcm24(wet * 8388608.f + dry * pcm[1]);
        s->write = (s->write + 1) & (CELESTE - 1);
    }
}
