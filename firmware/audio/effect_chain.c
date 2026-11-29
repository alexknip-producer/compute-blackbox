// SPDX-License-Identifier: GPL-3.0-only
#include "effect_chain.h"
#include "raw.h"

int effect_chain_prepare(EffectChain *chain, const EffectSlot *slots, unsigned count)
{
    if (count > EFFECT_CHAIN_CAPACITY || (count && !slots)) return 0;
    for (unsigned i = 0; i < count; ++i)
        if (slots[i].enabled && !slots[i].instance.process) return 0;

    chain->count = 0;
    for (unsigned i = 0; i < count; ++i)
        if (slots[i].enabled) chain->active[chain->count++] = slots[i].instance;
    return 1;
}

void effect_chain_process(const EffectChain *chain, const int32_t *input,
                          int32_t *tx, unsigned frames)
{
    if (input != tx)
        for (unsigned i = 0; i < frames * SLOTS; ++i) tx[i] = pcm24(input[i]);

    for (unsigned i = 0; i < chain->count; ++i) {
        const EffectInstance *instance = &chain->active[i];
        instance->process(instance->state, tx, frames);
    }
}
