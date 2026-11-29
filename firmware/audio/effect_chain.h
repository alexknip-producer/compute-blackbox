// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

// Internal CPU0 block interface. Process interleaved signed 24-bit stereo in
// place, returning samples in the same range. The caller owns each instance's
// parameters and history for as long as the processor is in the active chain.
typedef struct {
    void (*process)(void *state, int32_t *stereo, unsigned frames);
    void *state;
} EffectInstance;

typedef struct {
    EffectInstance instance;
    unsigned enabled;
} EffectSlot;

enum { EFFECT_CHAIN_CAPACITY = 8 };
typedef struct {
    EffectInstance active[EFFECT_CHAIN_CAPACITY];
    unsigned count;
} EffectChain;

// Foreground only. Stop audio or prepare an inactive chain before publishing
// it. Invalid settings leave the previous chain intact.
int effect_chain_prepare(EffectChain *chain, const EffectSlot *slots, unsigned count);

// Called only for a nonempty chain. The post-gate input can already be in tx.
void effect_chain_process(const EffectChain *chain, const int32_t *input,
                          int32_t *tx, unsigned frames);
