// SPDX-License-Identifier: GPL-3.0-or-later
#include "pitch-grains.h"

typedef struct {
    History history;
    Grain grains[POLY_OCTAVE ? 2 : 1];
#if !POLY_OCTAVE && !HARMONY
    float ratio, target, glide;
#endif
    unsigned key;
} Voice;
_Static_assert(sizeof(Voice) == (POLY_OCTAVE ? 16776 : HARMONY ? 16712 : 16724), "manifest state size");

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
    Grain *first = v->grains;
#if POLY_OCTAVE
    first->width = 1400.f * (48000.f / 44100.f);
    first->inc = .5f / first->width;
    v->grains[1].width = 1000.f * (48000.f / 44100.f);
    v->grains[1].inc = -1.f / v->grains[1].width;
    float dry = p[0] * .01f, down = p[2] * .012f, up = p[4] * .01f;
#elif HARMONY
    unsigned interval_index = p[0] * 10u / 101u;
    unsigned key = 1u + interval_index;
    if (key != v->key) {
        int semi = interval(interval_index);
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
        if (!v->key || (key & 255) != (v->key & 255)) {
            v->target = exp2_control((p[0] * .01f - .5f) * 4.f);
            if (!v->key) v->ratio = v->target;
        }
        if (!v->key || (key >> 8) != (v->key >> 8)) {
            float glide = p[4] * .01f;
            float inv = 1.f / (48000.f * (.003f + .6f * glide * glide));
            v->glide = inv * (1.f - .5f * inv);
        }
        v->key = key;
    }
    float mix = p[2] * .01f, dry = 1.f - mix;
#endif
    while (frames) {
        unsigned n = frames < RUN ? frames : RUN;
        unsigned w = h->write;
        // Longest tap is below 2100. Writing up to 16 input frames ahead
        // leaves all samples referenced by either head intact.
        for (unsigned i = 0; i < n; ++i) {
            unsigned at = (w + i) & MASK;
            float x = llfx_mono(pcm + 2*i) * (1.f / 8388608.f);
            h->ring[at] = x;
            if (at < WINDOW) h->ring[RING + at] = x;
        }
        float voice[POLY_OCTAVE ? 2 : 1][RUN];
#if !HARMONY && !POLY_OCTAVE
        voice_run(first, h, voice[0], n, v->ratio, v->target, v->glide, &v->ratio);
#else
        for (unsigned j = 0; j < (POLY_OCTAVE ? 2u : 1u); ++j)
            voice_run(&v->grains[j], h, voice[j], n, 0.f, 0.f, 0.f, 0);
#endif
        for (unsigned i = 0; i < n; ++i, pcm += 2) {
#if POLY_OCTAVE
            float wet = down * voice[0][i] + up * voice[1][i];
#else
            float wet = mix * voice[0][i];
#endif
            float x = h->ring[(w + i) & MASK] * 8388608.f;
            pcm[0] = pcm[1] = pcm24(dry * x + wet * 8388608.f);
        }
        h->write = (w + n) & MASK;
        frames -= n;
    }
}
