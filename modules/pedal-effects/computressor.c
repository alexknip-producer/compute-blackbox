// SPDX-License-Identifier: GPL-3.0-or-later
// Stereo-linked adaptation of the Pitschmaschine CHURCH ORGAN AGC and key.
#include "dsp.h"

typedef struct {
    float envelope, slow, key_gain;
    float dry, wet, dry_step, wet_step;
    unsigned mix_settings, ramp, key;
} Computressor;
_Static_assert(sizeof(Computressor) == 40, "manifest state size");

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Computressor *s = state;
    float open = exp2_control(((int)p[0] - 75) * .166096405f);
    float close = .5f * open, knee = 11.f / close;
    // 1/(tau + 0.5) approximates 1-exp(-1/tau) to better than 0.004%.
    unsigned attack_ms = p[1] | (unsigned)p[2] << 8;
    unsigned release_ms = p[3] | (unsigned)p[4] << 8;
    float attack = 1.f / (48.f * attack_ms + .5f);
    float release = 1.f / (48.f * release_ms + .5f);
    unsigned settings = 1 + p[5] + ((unsigned)p[6] << 8);
    float dry_target = p[6] * .01f;
    // Land exactly on the target after a short ramp, including unity dry.
    float wet_target = (1.f - dry_target) * exp2_control(((int)p[5] - 60) * .166096405f);
    if (settings != s->mix_settings) {
        if (s->mix_settings) {
            s->dry_step = (dry_target - s->dry) / 64.f;
            s->wet_step = (wet_target - s->wet) / 64.f;
            s->ramp = 64;
        } else {
            s->dry = dry_target;
            s->wet = wet_target;
        }
        s->mix_settings = settings;
    }
    for (unsigned i = 0; i < frames; ++i, pcm += 2) {
        float l = __builtin_fabsf((float)pcm[0]), r = __builtin_fabsf((float)pcm[1]);
        float peak = (l > r ? l : r) * (1.f / 8388608.f);
        s->envelope += (peak - s->envelope) * (peak > s->envelope ? .020617819f : .0006942034f);
        s->slow += (s->envelope - s->slow) * (s->envelope > s->slow ? .020617819f : .0001388792f);
        s->key = s->envelope > (s->key ? close : open);
        // Reopening during release starts at the instantaneous envelope.
        s->key_gain += ((float)s->key - s->key_gain) * (s->key ? attack : release);
        if (s->key_gain < 1.e-6f) s->key_gain = 0.f;

        float agc = .25f / (s->slow + .004f);
        // Fade out makeup gain across the hysteresis band. Below the closing
        // threshold even a long release can pass noise only at unity or less.
        float cap = 1.f + (s->envelope - close) * knee;
        cap = cap < 1.f ? 1.f : cap > 12.f ? 12.f : cap;
        if (agc > cap) agc = cap;
        if (s->ramp) {
            if (--s->ramp) {
                s->dry += s->dry_step;
                s->wet += s->wet_step;
            } else {
                s->dry = dry_target;
                s->wet = wet_target;
            }
        }
        float gain = s->dry + s->wet * (agc * s->key_gain);
        pcm[0] = pcm24(pcm[0] * gain);
        pcm[1] = pcm24(pcm[1] * gain);
    }
}
