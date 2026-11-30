// SPDX-License-Identifier: GPL-3.0-or-later
// Stereo LLFX port of pitschmaschine's mistress_block (049b8bb).
// Based on Dataforte's Eclectic Mistress, GPL-2.0-or-later.
#include "llfx.h"

enum { RING = 580 }; // 12 ms at 48 kHz, plus adjacent interpolation taps
typedef struct {
    float ring[RING];
    float z1, z2;
    float phase, pos, volume, target, increment;
    unsigned write;
    uint8_t ready, rate_control, volume_control;
} Mistress;
_Static_assert(LLFX_SAMPLE_RATE == 48000, "filter coefficients are for 48 kHz");
_Static_assert(sizeof(Mistress) == 2356, "update LLFX state size");

// Parameter changes only. Integer knob positions allow a small integer power
// in place of an imported libm function in the relocation-free module.
static inline __attribute__((always_inline)) float power(float base, unsigned n)
{
    float gain = 1.f;
    while (n) {
        if (n & 1) gain *= base;
        base *= base;
        n >>= 1;
    }
    return gain;
}

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Mistress *s = state;
    if (!s->ready || p[0] != s->rate_control) {
        s->rate_control = p[0];
        s->increment = (.067f / LLFX_SAMPLE_RATE) * power(1.0489871106f, p[0]);
    }
    if (!s->ready || p[5] != s->volume_control) {
        s->volume_control = p[5];
        unsigned db_above_min = (p[5]*18u + 50) / 100;
        s->target = .251188643f * power(1.122018454f, db_above_min);
        if (!s->ready) s->volume = s->target;
    }
    s->ready = 1;
    float increment=llfx_sync_hz(p,0.f)*(1.f/48000.f);
    if (!increment) increment=s->increment;
    float depth = p[1]*.01f, color = p[2]*.01f, mix = p[4]*.01f;
    float upper = color > .6f ? (color-.6f)*2.5f : 0.f;
    float feedback = .5f*color + .42f*upper*upper;
    unsigned w = s->write;
    for (unsigned i = 0; i < frames; ++i, pcm += 2) {
        float pos = depth;
        if (p[3] < 50) {
            s->phase += increment;
            if (s->phase >= 1.f) s->phase -= 1.f;
            float triangle = 1.f - __builtin_fabsf(2.f*s->phase-1.f);
            pos = triangle*(.05f+.95f*depth);
        }
        s->pos += .015f*(pos-s->pos);
        float delay = LLFX_SAMPLE_RATE*(.0012f+.0108f*s->pos);
        int whole = (int)delay;
        float frac = delay-whole;
        int a = (int)w-whole;
        if (a < 0) a += RING;
        int b = a ? a-1 : RING-1;
        int tap = frac >= .5f ? b : a;
        s->volume += .002f*(s->target-s->volume);
        float input = llfx_mono(pcm)*(1.f/8388608.f);
        float comb = input + feedback*s->ring[tap];
        s->ring[w] = comb;
        float first = s->ring[a];
        float x = comb + first + frac*(s->ring[b]-first);
        // 6 kHz Butterworth low-pass from the original at 48 kHz.
        float y = .097631073f*x + s->z1;
        s->z1 = .195262146f*x + .942809042f*y + s->z2;
        s->z2 = .097631073f*x - .333333333f*y;
        for (unsigned ch = 0; ch < 2; ++ch) {
            float dry = pcm[ch]*(1.f/8388608.f);
            float out = (dry+mix*(.5f*y-dry))*s->volume*8388608.f;
            if (out > 8388607.f) out = 8388607.f;
            if (out < -8388608.f) out = -8388608.f;
            pcm[ch] = (int32_t)out;
        }
        if (++w == RING) w = 0;
    }
    s->write = w;
}
