// SPDX-License-Identifier: GPL-3.0-only
#include "effect_route.h"
#include "raw.h"

int effect_route_bytes(const EffectBranch branches[2], size_t *bytes)
{
    size_t needed = 0;
    for (unsigned b = 0; b < 2; ++b) {
        const EffectBranch *branch = &branches[b];
        if (!branch->gain) continue;
        if (branch->gain > EFFECT_UNITY || (branch->count && !branch->slots)) return 0;
        for (unsigned i = 0; i < branch->count; ++i) {
            const EffectSlot *slot = &branch->slots[i];
            if (!slot->enabled) continue;
            if (!slot->instance.process || needed > SIZE_MAX - sizeof(EffectInstance)) return 0;
            needed += sizeof(EffectInstance);
        }
    }
    if (needed && branches[0].gain && branches[1].gain) {
        size_t block = EFFECT_FRAMES * SLOTS * sizeof(int32_t);
        if (needed > SIZE_MAX - block) return 0;
        needed += block;
    }
    *bytes = needed;
    return 1;
}

int effect_route_prepare(EffectRoute *route, const EffectBranch branches[2],
                         void *storage, size_t bytes)
{
    size_t needed;
    if (!effect_route_bytes(branches, &needed) || needed > bytes) return 0;
    if (needed && (!storage || (uintptr_t)storage % _Alignof(EffectInstance))) return 0;

    EffectInstance *active = storage;
    EffectRoute next = {.active = active};
    for (unsigned b = 0; b < 2; ++b) {
        const EffectBranch *branch = &branches[b];
        next.gain[b] = branch->gain;
        if (!branch->gain) continue;
        for (unsigned i = 0; i < branch->count; ++i)
            if (branch->slots[i].enabled) active[next.count++] = branch->slots[i].instance;
        if (b == 0) next.split = next.count;
    }
    if (next.count && next.gain[0] && next.gain[1])
        next.scratch = (int32_t *)(active + next.count);
    *route = next;
    return 1;
}

static void run_instances(const EffectInstance *active, size_t count, int32_t *block,
                          unsigned frames)
{
    for (size_t i = 0; i < count; ++i)
        active[i].process(active[i].state, block, frames);
}

static int32_t route_sample(int32_t sample)
{
#if COMPUTE_M7
    const int limit = 8 * (1 << 23);
    return sample >= limit ? limit - 1 : sample < -limit ? -limit : sample;
#else
    return audio_clip24(sample);
#endif
}

void effect_route_process(const EffectRoute *route, const int32_t *input,
                          int32_t *tx, unsigned frames)
{
    unsigned words = frames * SLOTS;
    if (input != tx)
        for (unsigned i = 0; i < words; ++i) tx[i] = pcm24(input[i]);

    int32_t *other = route->scratch;
    if (!other) {
        run_instances(route->active, route->count, tx, frames);
        int gain = (int)(route->gain[0] + route->gain[1]);
        if (gain != EFFECT_UNITY)
            for (unsigned i = 0; i < words; ++i)
                tx[i] = route_sample((int32_t)((int64_t)tx[i] * gain / EFFECT_UNITY));
        return;
    }

    // Save the common input before the first in-place processor writes to tx.
    for (unsigned i = 0; i < words; ++i) other[i] = tx[i];
    run_instances(route->active, route->split, tx, frames);
    run_instances(route->active + route->split, route->count - route->split, other, frames);
    int a = (int)route->gain[0], b = (int)route->gain[1];
    if (a == EFFECT_UNITY/2 && b == EFFECT_UNITY/2) {
        for (unsigned i=0;i<words;++i) tx[i]=(tx[i]+other[i])/2;
        return;
    }
    for (unsigned i = 0; i < words; ++i) {
        int32_t mix = (int32_t)(((int64_t)tx[i] * a + (int64_t)other[i] * b) / EFFECT_UNITY);
        tx[i] = route_sample(mix);
    }
}
