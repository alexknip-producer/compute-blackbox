// SPDX-License-Identifier: GPL-3.0-or-later
// Pitschmaschine CE Chorus and Dimension, specialized when packaged.
#include "dsp.h"

#if DIMENSION
enum { LINE = 348 }; // 6 ms + 1.2 ms sweep
#else
enum { LINE = 578 }; // 6 ms + 6 ms sweep + adjacent interpolation tap
#endif
typedef struct {
    float ring[LINE][2], phase;
    Filter low[2];
    unsigned write;
} Chorus;
_Static_assert(sizeof(Chorus) == LINE * 8 + 24, "manifest state size");

INLINE float read_tap(Chorus *s, unsigned ch, float delay)
{
    int n = (int)delay;
    int a = (int)s->write - n;
    if (a < 0) a += LINE;
    int b = a ? a - 1 : LINE - 1;
    int before = a + 1 == LINE ? 0 : a + 1;
    int after = b ? b - 1 : LINE - 1;
    float y0 = s->ring[before][ch], y1 = s->ring[a][ch], y2 = s->ring[b][ch], y3 = s->ring[after][ch];
    float f = delay - n, c1 = .5f * (y2 - y0), c3 = .5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * f + (y0 - y1 + c1 - c3)) * f + c1) * f + y1;
}

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Chorus *s = state;
#if DIMENSION
    unsigned mode = control(p, 0);
    float inc = llfx_sync_hz(p,mode <= 2 ? .25f : .5f) / 48000.f;
    float sweep = mode == 1 ? 24.f : mode == 2 ? 43.2f : mode == 3 ? 33.6f : 57.6f;
    float mix = p[2] * .005f;
    const Poles lp = {0.154455462f, -0.617821847f, 0.235643694f}; // 8 kHz, Q=.7
#else
    float rate = p[0] * .01f;
    float inc = llfx_sync_hz(p,.1f + 6.f * rate * rate) / 48000.f;
    float sweep = 24.f + 2.64f * p[2];
    float mix = p[4] * .005f;
    const Poles lp = {0.113583451f, -0.841718901f, 0.296052707f}; // 6.6 kHz, Q=.7
#endif
    for (unsigned i = 0; i < frames; ++i, pcm += 2) {
        s->phase = wrap1(s->phase + inc);
        float tri = 4.f * __builtin_fabsf(s->phase - .5f) - 1.f;
        for (unsigned ch = 0; ch < 2; ++ch) {
            float dry = pcm[ch];
            s->ring[s->write][ch] = dry;
            float motion = ch ? -tri : tri;
#if !DIMENSION
            motion = .5f + .5f * motion;
#endif
            float wet = filter(&s->low[ch], lp, read_tap(s, ch, 288.f + sweep * motion), 2.f);
            pcm[ch] = pcm24(dry + mix * (wet - dry));
        }
        if (++s->write == LINE) s->write = 0;
    }
}
