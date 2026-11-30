// SPDX-License-Identifier: GPL-3.0-or-later
#define GRAIN_RING 4096
#define GRAIN_CHANNELS 2
#define GRAIN_OFFSET 512
#define GRAIN_CORR 64
#define GRAIN_RESET 0
#include "grains.h"

typedef struct {
    History history;
    Grain first;
#if POLY_OCTAVE
    Grain second;
#elif !HARMONY
    float ratio, target, glide;
#endif
    unsigned key;
} Voice;
_Static_assert(sizeof(Voice) == (POLY_OCTAVE ? 32892 : HARMONY ? 32836 : 32848), "manifest state size");

INLINE int interval(unsigned i)
{
    int distance = i >= 5 ? (int)i - 5 : 4 - (int)i;
    int semi = 3 + distance + (distance >= 3) + 4 * (distance == 4);
    return i >= 5 ? semi : -semi;
}

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Voice *v = state;
    History *h = &v->history;
    Grain *first = &v->first;
#if POLY_OCTAVE
    first->width = 1400.f * (48000.f / 44100.f);
    first->inc = .5f / first->width;
    v->second.width = 1000.f * (48000.f / 44100.f);
    v->second.inc = -1.f / v->second.width;
    float dry = p[0] * .01f, down = p[2] * .012f, up = p[4] * .01f;
#elif HARMONY
    unsigned key = 1u + p[0];
    if (key != v->key) {
        int semi = interval(p[0] * 10u / 101u);
        first->width = (semi < 0 ? 1400.f : 1100.f) * (48000.f / 44100.f);
        first->inc = (1.f - exp2_control(semi / 12.f)) / first->width;
        first->step = first->pending = 0;
        v->key = key;
    }
    float dry = 1.f, mix = p[2] * .011f;
#else
    // pitchmaschine-v44 WHAMMY: continuous SHIFT (-24..+24), MIX, GLIDE.
    unsigned key = 1u + p[0] + (p[4] << 8);
    if (key != v->key) {
        first->width = 1400.f * (48000.f / 44100.f);
        v->target = exp2_control((p[0] * .01f - .5f) * 4.f);
        if (!v->key) v->ratio = v->target;
        float glide = p[4] * .01f;
        float inv = 1.f / (48000.f * (.003f + .6f * glide * glide));
        v->glide = inv * (1.f - .5f * inv);
        v->key = key;
    }
    float mix = p[2] * .01f, dry = 1.f - mix;
#endif
    for (unsigned i = 0; i < frames; ++i, pcm += 2) {
        for (unsigned ch = 0; ch < 2; ++ch) h->ring[h->write][ch] = pcm[ch] * (1.f / 8388608.f);
#if !HARMONY && !POLY_OCTAVE
        v->ratio += (v->target - v->ratio) * v->glide;
        first->inc = (1.f - v->ratio) * (44100.f / (48000.f * 1400.f));
#endif
        Heads a = advance_heads(first, h);
#if POLY_OCTAVE
        Heads b = advance_heads(&v->second, h);
#endif
        for (unsigned ch = 0; ch < 2; ++ch) {
#if POLY_OCTAVE
            float wet = down * grain_output(h, a, ch) + up * grain_output(h, b, ch);
#else
            float wet = mix * grain_output(h, a, ch);
#endif
            pcm[ch] = pcm24(dry * pcm[ch] + wet * 8388608.f);
        }
        h->write = (h->write + 1) & MASK;
    }
}
