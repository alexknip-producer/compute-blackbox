// SPDX-License-Identifier: GPL-3.0-or-later
// Stereo-linked adaptation of the Pitschmaschine CHURCH ORGAN AGC and key.
#include "dsp.h"

typedef struct {
    float envelope, slow, key_gain;
    float open, close, knee, attack, release;
    float dry, wet, dry_step, wet_step, dry_target, wet_target;
    unsigned mix_settings;
    uint16_t attack_ms, release_ms;
    uint8_t threshold, ramp, key;
} Computressor;
_Static_assert(sizeof(Computressor) == 68, "manifest state size");

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Computressor *s = state;
    unsigned threshold = p[0] + 1u;
    if (threshold != s->threshold) {
        s->open = exp2_control(((int)p[0] - 75) * .166096405f);
        s->close = .5f * s->open;
        s->knee = 11.f / s->close;
        s->threshold = threshold;
    }
    // 1/(tau + 0.5) approximates 1-exp(-1/tau) to better than 0.004%.
    unsigned attack_ms = p[1] | (unsigned)p[2] << 8;
    unsigned release_ms = p[3] | (unsigned)p[4] << 8;
    if (attack_ms != s->attack_ms || !s->mix_settings) {
        s->attack = 1.f / (48.f * attack_ms + .5f);
        s->attack_ms = attack_ms;
    }
    if (release_ms != s->release_ms || !s->mix_settings) {
        s->release = 1.f / (48.f * release_ms + .5f);
        s->release_ms = release_ms;
    }
    unsigned settings = 1 + p[5] + ((unsigned)p[6] << 8);
    if (settings != s->mix_settings) {
        s->dry_target = p[6] * .01f;
        s->wet_target = (1.f - s->dry_target) * exp2_control(((int)p[5] - 60) * .166096405f);
        if (s->mix_settings) {
            s->dry_step = (s->dry_target - s->dry) * (1.f / 64.f);
            s->wet_step = (s->wet_target - s->wet) * (1.f / 64.f);
            s->ramp = 64;
        } else {
            s->dry = s->dry_target;
            s->wet = s->wet_target;
        }
        s->mix_settings = settings;
    }
    const float open = s->open, close = s->close, knee = s->knee;
    const float attack = s->attack, release = s->release;
    float envelope = s->envelope, slow = s->slow, key_gain = s->key_gain;
    float dry = s->dry, wet = s->wet;
    unsigned key = s->key, ramp = s->ramp;
    for (unsigned i = 0; i < frames; ++i, pcm += 2) {
        float l = __builtin_fabsf((float)pcm[0]), r = __builtin_fabsf((float)pcm[1]);
        float peak = (l > r ? l : r) * (1.f / 8388608.f);
        envelope += (peak - envelope) * (peak > envelope ? .020617819f : .0006942034f);
        slow += (envelope - slow) * (envelope > slow ? .020617819f : .0001388792f);
        key = envelope > (key ? close : open);
        // Reopening during release starts at the instantaneous envelope.
        key_gain += ((float)key - key_gain) * (key ? attack : release);
        if (key_gain < 1.e-6f) key_gain = 0.f;

        if (ramp) {
            if (--ramp) {
                dry += s->dry_step;
                wet += s->wet_step;
            } else {
                dry = s->dry_target;
                wet = s->wet_target;
            }
        }
        // PI32 provides native float division. The detector and gain remain
        // at audio rate so the makeup cap follows even short transients.
        float agc = .25f / (slow + .004f);
        float cap = 1.f + (envelope - close) * knee;
        cap = cap < 1.f ? 1.f : cap > 12.f ? 12.f : cap;
        if (agc > cap) agc = cap;
        float gain = dry + wet * (agc * key_gain);
        pcm[0] = pcm24(pcm[0] * gain);
        pcm[1] = pcm24(pcm[1] * gain);
    }
    s->envelope = envelope;
    s->slow = slow;
    s->key_gain = key_gain;
    s->key = key;
    s->ramp = ramp;
    s->dry = dry;
    s->wet = wet;
}
