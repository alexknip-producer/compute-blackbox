// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp.h"

typedef struct {
    float envelope, attack, makeup;
    unsigned controls;
} Squash;
_Static_assert(sizeof(Squash) == 16, "manifest state size");

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Squash *s = state;
    unsigned key = 1u + p[0] + (p[2] << 8) + (p[4] << 16);
    float k = p[0] * .1f;
    if (key != s->controls) {
        s->controls = key;
        float inv = 1.f / (48.f * (1.f + p[2] * .49f));
        s->attack = inv * (1.f - .5f * inv);
        s->makeup = exp2_control((-6.f + .18f * p[4]) * .1660964f) * (1.f + .15f * k);
    }
    for (unsigned i = 0; i < frames; ++i, pcm += 2) {
        float l = __builtin_fabsf((float)pcm[0]), r = __builtin_fabsf((float)pcm[1]);
        float peak = (l > r ? l : r) * (1.f / 8388608.f);
        s->envelope += (peak - s->envelope) * (peak > s->envelope ? s->attack : .000138879f);
        float gain = s->makeup / (1.f + 4.f * k * s->envelope);
        pcm[0] = pcm24(pcm[0] * gain);
        pcm[1] = pcm24(pcm[1] * gain);
    }
}
