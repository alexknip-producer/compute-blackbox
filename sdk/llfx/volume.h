// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "llfx.h"

// Linear output trim: 0 mutes, 50 is unity, 100 doubles the amplitude.
typedef struct { float gain, target, step; unsigned phase; /* 0 cold, 1 settled, otherwise remaining frames + 1 */ } LlfxVolume;
static inline __attribute__((always_inline)) void llfx_volume_set(LlfxVolume *s, unsigned value)
{
    float target=value*.02f;
    if (!s->phase) {
        s->gain=s->target=target;
        s->phase=1;
    } else if (target!=s->target) {
        s->target=target;
        s->step=(target-s->gain)*(1.f/64.f);
        s->phase=65;
    }
}
static inline __attribute__((always_inline)) float llfx_volume_tick(LlfxVolume *s)
{
    if (s->phase>1) s->gain=--s->phase==1 ? s->target : s->gain+s->step;
    return s->gain;
}
