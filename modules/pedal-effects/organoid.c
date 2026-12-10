// SPDX-License-Identifier: GPL-3.0-or-later
// CHURCH ORGAN pitch ranks; COMPUTRESSOR v3 envelope and capped AGC.
#define GRAIN_RING 2048
#define GRAIN_OFFSET 512
#define GRAIN_CORR 64
#define GRAIN_RESET 0
#define GRAIN_LINEAR_SCAN 1
#include "grains.h"

typedef struct {
    History input;
    Grain rank[3];
    float low, envelope, slow, key_gain;
    float open, close, knee, attack, release;
    float level[3], fundamental, agc_mix;
    unsigned stops, key;
    uint16_t attack_ms, release_ms;
    uint8_t threshold, initialized;
} Organoid;
_Static_assert(sizeof(Organoid) == 8428, "manifest state size");
_Static_assert(3 + 1524 + GRAIN_OFFSET + 1 < GRAIN_RING, "grain history too short");

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Organoid *s = state;
    // ABI 1.4: byte-aligned drawbars, dry, AGC, threshold, then u16 A/R.
    unsigned stops = p[0] | ((unsigned)p[1] << 8) |
                     ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
    if (!s->initialized || stops != s->stops) {
        float norm = 1.f / (35.f + p[0] + p[1] + p[2] + p[3]);
        s->level[0] = 1.3f * p[0] * norm;
        s->fundamental = p[1] * norm;
        s->level[1] = p[2] * norm;
        s->level[2] = .8f * p[3] * norm;
        s->stops = stops;
    }
    unsigned threshold = p[6] + 1u;
    if (threshold != s->threshold) {
        s->open = exp2_control(((int)p[6] - 75) * .166096405f);
        s->close = .5f * s->open;
        s->knee = 11.f / s->close;
        s->threshold = threshold;
    }
    unsigned attack_ms = p[7] | ((unsigned)p[8] << 8);
    unsigned release_ms = p[9] | ((unsigned)p[10] << 8);
    if (!s->initialized || attack_ms != s->attack_ms) {
        s->attack = 1.f / (48.f * attack_ms + .5f);
        s->attack_ms = attack_ms;
    }
    if (!s->initialized || release_ms != s->release_ms) {
        s->release = 1.f / (48.f * release_ms + .5f);
        s->release_ms = release_ms;
    }
    const unsigned agc_on = p[5] != 0;
    if (!s->initialized) {
        s->rank[0].width = 1400.f * (48000.f / 44100.f);
        s->rank[0].inc = .5f / (1400.f * (48000.f / 44100.f));
        s->rank[1].width = 1000.f * (48000.f / 44100.f);
        s->rank[1].inc = -1.f / (1000.f * (48000.f / 44100.f));
        s->rank[2].width = 800.f * (48000.f / 44100.f);
        s->rank[2].inc = -3.f / (800.f * (48000.f / 44100.f));
        s->agc_mix = (float)agc_on;
        s->initialized = 1;
    }

    History *h = &s->input;
    const float open = s->open, close = s->close, knee = s->knee;
    const float attack = s->attack, release = s->release;
    const float dry = .01f * p[4], fundamental = s->fundamental;
    float envelope = s->envelope, slow = s->slow, key_gain = s->key_gain;
    float low = s->low, agc_mix = s->agc_mix;
    unsigned key = s->key, write = h->write;
    for (unsigned i = 0; i < frames; ++i, pcm += 2) {
        // Linked detector is intentionally not taken from the mono sum.
        float l = __builtin_fabsf((float)pcm[0]), r = __builtin_fabsf((float)pcm[1]);
        float peak = (l > r ? l : r) * (1.f / 8388608.f);
        envelope += (peak - envelope) * (peak > envelope ? .020617819f : .0006942034f);
        key = envelope > (key ? close : open);
        key_gain += ((float)key - key_gain) * (key ? attack : release);
        if (key_gain < 1.e-6f) key_gain = 0.f;

        float x = llfx_mono(pcm) * (1.f / 8388608.f);
        // No slow follower, makeup arithmetic or division in the settled OFF path.
        // On live edits ramp the AGC contribution over 64 frames.
        if (agc_on || agc_mix > 0.f) {
            if (agc_on) {
                if (agc_mix == 0.f) slow = envelope;
                if (agc_mix < 1.f) agc_mix += 1.f / 64.f;
            } else {
                agc_mix -= 1.f / 64.f;
            }
            if (agc_mix > 0.f) {
                slow += (envelope - slow) * (envelope > slow ? .020617819f : .0001388792f);
                float agc = .25f / (slow + .004f);
                float cap = 1.f + (envelope - close) * knee;
                cap = cap < 1.f ? 1.f : cap > 12.f ? 12.f : cap;
                if (agc > cap) agc = cap;
                x *= 1.f + agc_mix * (agc - 1.f);
            }
        }
        h->ring[write] = x;
        h->write = write;
        low += (6.28318531f * 2200.f / 48000.f) * (x - low);
        float pipes = fundamental * low;
        for (unsigned j = 0; j < 3; ++j) {
            float level = s->level[j];
            if (level == 0.f) continue;
            Heads heads = advance_heads(&s->rank[j], h);
            pipes += level * grain_output(h, heads);
        }
        write = (write + 1) & MASK;
        // Straight drawbar sum. No Celeste, no nonlinear wet shaper.
        float wet = pipes * (8388608.f * key_gain);
        pcm[0] = pcm24(wet + dry * pcm[0]);
        pcm[1] = pcm24(wet + dry * pcm[1]);
    }
    h->write = write;
    s->low = low;
    s->envelope = envelope;
    s->slow = slow;
    s->key_gain = key_gain;
    s->key = key;
    s->agc_mix = agc_mix;
}
