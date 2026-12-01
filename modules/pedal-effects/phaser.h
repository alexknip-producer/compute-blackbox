// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp.h"

typedef struct {
    float phase, z[2][4];
#if STONE
    float feedback[2];
#elif VIBE
    float lamp[2];
#endif
} Phaser;
_Static_assert(sizeof(Phaser) == (STONE || VIBE ? 44 : 36), "manifest state size");

INLINE float coefficient(float hz)
{
    if (hz > 21600.f) hz = 21600.f;
    float w = hz * (3.14159265f / 48000.f);
    return (1.f - w) / (1.f + w);
}

INLINE float stage(float *z, float x, float a)
{
    float y = *z - a * x;
    *z = x + a * y;
    return y;
}

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Phaser *s = state;
    float r = p[0] * .01f;
    float inc = llfx_sync_hz(p,VIBE ? .5f + 11.5f * r * r : STONE ? .05f + 7.f * r * r : .1f + 7.9f * r * r) / 48000.f;
#if VIBE
    float depth = p[2] * 12.f, mix = p[4] * .01f;
#elif STONE
    float span = 300.f + 31.f * p[4], fb = p[2] * .007f;
#else
    float span = 240.f + 17.f * p[2];
#endif
    for (unsigned i = 0; i < frames; ++i, pcm += 2) {
        s->phase = wrap1(s->phase + inc);
        float lfo = .5f * lfo_sin(s->phase);
        for (unsigned ch = 0; ch < 2; ++ch) {
            float u = ch ? .5f - lfo : .5f + lfo;
            float dry = pcm[ch], wet = dry;
            float *z = s->z[ch];
#if VIBE
            float delta = u - s->lamp[ch];
            s->lamp[ch] += delta * (delta > 0 ? .0034662f : .0006942f);
            float hz = 60.f + depth * s->lamp[ch];
            wet = stage(z, wet, coefficient(hz));
            wet = stage(z + 1, wet, coefficient(.068f * hz));
            wet = stage(z + 2, wet, coefficient(31.9f * hz));
            wet = stage(z + 3, wet, coefficient(3.19f * hz));
            pcm[ch] = pcm24(dry + mix * (wet - dry));
#else
            float a = coefficient((STONE ? 100.f : 60.f) + span * u * u);
#if STONE
            wet += fb * s->feedback[ch];
#endif
            for (unsigned k = 0; k < 4; ++k) wet = stage(z + k, wet, a);
#if STONE
            s->feedback[ch] = wet;
#endif
            pcm[ch] = pcm24(.5f * (dry + wet));
#endif
        }
    }
}
