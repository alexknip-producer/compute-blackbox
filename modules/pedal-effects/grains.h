// SPDX-License-Identifier: GPL-3.0-or-later
// Pitschmaschine-v44 ps_voice_al and Ettorebox beta-54 fixed HARMONY.
// One mono pair of SOLA heads. Correlation aligns adjacent
// grains; it does not detect a note or choose a musical interval.
#include "dsp.h"

enum { RING = GRAIN_RING, MASK = RING - 1 };
typedef struct {
    float phase, width, inc, offset[2], best_score;
    int ref, candidate, step, best, limit, scan, pending;
} Grain;
typedef struct {
    float ring[RING];
    unsigned write, valid;
} History;

INLINE float read_voice(History *s, float delay)
{
    unsigned n = (unsigned)delay, pos = (s->write - n) & MASK;
    float a = s->ring[pos];
    float b = s->ring[(pos - 1) & MASK];
#if GRAIN_RESET
    if (s->valid < n) return 0.f;
    if (s->valid == n) b = 0.f;
#endif
    return a + (delay - n) * (b - a);
}

// Evaluate one offset per frame. Coarse and fine scans finish before the silent head restarts. Both
// anchors reference frozen history, including across DMA call boundaries.
INLINE void align_candidate(Grain *s, History *history)
{
    int stride = s->step == 8 ? 4 : 2;
    float dot = 0.f, energy = 1.e-9f;
#ifdef GRAIN_LINEAR_SCAN
    _Static_assert(GRAIN_CORR%16==0,"four correlation strides must fit");
    int ref=s->ref & MASK, candidate=(s->candidate-s->scan) & MASK;
    if(ref>=GRAIN_CORR-1 && candidate>=GRAIN_CORR-1) {
        const float *a=history->ring+ref, *b=history->ring+candidate;
        // Each candidate uses one stride throughout. Fold four products per
        // loop branch, preserving the original accumulation order.
        for(int j=0;j<GRAIN_CORR;j+=4*stride) {
            for (int k=0;k<4;++k) {
                int at=j+k*stride;
                float v=b[-at];
                dot+=a[-at]*v;
                energy+=v*v;
            }
        }
    } else
#endif
    for (int j = 0; j < GRAIN_CORR; j += stride) {
        float a = history->ring[(s->ref - j) & MASK];
        float b = history->ring[(s->candidate - s->scan - j) & MASK];
        dot += a * b;
        energy += b * b;
    }
    // Squaring the normalized correlation preserves its order with sign.
    float score = dot * __builtin_fabsf(dot) / energy;
    if (score > s->best_score) {
        s->best_score = score;
        s->best = s->scan;
    }
    s->scan += s->step;
    if (s->scan <= s->limit) return;
    if (s->step == 1) {
        s->step = 0;
        return;
    }
    s->step = 1;
    s->scan = s->best > 7 ? s->best - 7 : 0;
    s->limit = s->best + 7 < GRAIN_OFFSET ? s->best + 7 : GRAIN_OFFSET;
    s->best_score = -1.e30f;
}

typedef struct {
    float a, b, gain;
} Heads;
INLINE Heads advance_heads(Grain *s, History *history)
{
    float old = s->phase, a = wrap1(old + s->inc);
    int crossed = (old < .5f) != (a < .5f);
    if (crossed) {
        unsigned restarted = __builtin_fabsf(old - a) > .5f ? 0 : 1;
        if (s->pending && !s->step) s->offset[restarted] = s->best;
        s->pending = s->step = 0;
    }
    s->phase = a;
    float half = a >= .5f ? a - .5f : a;
    float left = s->inc > 0 ? .5f - half : half;
    if (s->inc != 0.f && (!GRAIN_RESET || history->valid >= RING) && !s->pending &&
        left <= (GRAIN_OFFSET / 8 + 20) * __builtin_fabsf(s->inc)) {
        unsigned next = s->inc > 0 ? a < .5f : a >= .5f;
        s->ref = (int)history->write - (int)(3.f + .5f * s->width + s->offset[1 - next]);
        s->candidate = (int)history->write - (int)(3.f + (s->inc < 0 ? s->width : 0.f));
        s->best_score = -1.e30f;
        s->pending = 1;
        s->step = 8;
        s->best = s->scan = 0;
        s->limit = GRAIN_OFFSET;
    }
    if (s->step) align_candidate(s, history);
    float b = wrap1(a + .5f);
    float da = 3.f + a * s->width + s->offset[0], db = 3.f + b * s->width + s->offset[1];
    float g = lfo_sin(.5f * a);
    g *= g;
    return (Heads){da, db, g};
}

INLINE float grain_output(History *s, Heads h)
{
    return read_voice(s, h.a) * h.gain + read_voice(s, h.b) * (1.f - h.gain);
}
