// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "llfx.h"

// Stereo-linked STUTTER onset detector for native 48 kHz PCM24.
// Feed the dry input once per frame. Arm on entry to attack mode.
static inline __attribute__((always_inline)) int llfx_attack_threshold(const int32_t *pcm,
        float *fast,float *slow,unsigned *cooldown,uint8_t *armed,float threshold)
{
    float l=__builtin_fabsf((float)pcm[0]), r=__builtin_fabsf((float)pcm[1]);
    float peak=l>r ? l : r;
    *fast+=(peak-*fast)*(peak>*fast ? .125f : .002f);
    *slow+=(*fast-*slow)*.0007f;
    if (*cooldown) --*cooldown;
    if (*fast<*slow*1.25f+threshold*(4096.f/12000.f)) *armed=1;
    return !*cooldown && *armed && *fast>*slow*2.f+threshold;
}
static inline __attribute__((always_inline)) int llfx_attack(const int32_t *pcm,
        float *fast,float *slow,unsigned *cooldown,uint8_t *armed)
{
    return llfx_attack_threshold(pcm,fast,slow,cooldown,armed,12000.f);
}
enum { LLFX_ATTACK_COOLDOWN=1440 }; // 30 ms at 48 kHz

// Profile 3/4 byte 23: one-based frame offset, 255 for no onset, zero
// on older hosts that leave the reserved byte clear.
static inline int llfx_input_attack(const uint8_t *p, unsigned frame, const int32_t *pcm,
        float *fast,float *slow,unsigned *cooldown,uint8_t *armed)
{
    if (p[LLFX_INPUT_ATTACK]) return p[LLFX_INPUT_ATTACK]==frame+1;
    return llfx_attack(pcm,fast,slow,cooldown,armed);
}
