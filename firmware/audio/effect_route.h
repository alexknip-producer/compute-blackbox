// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stddef.h>
#include <stdint.h>

// Internal CPU0 block interface. Each instance owns its parameters and history.
// Process interleaved signed stereo in place. Unity is 2^23 counts per full scale.
typedef struct {
    void (*process)(void *state, int32_t *stereo, unsigned frames);
    void *state;
} EffectInstance;

typedef struct {
    EffectInstance instance;
    unsigned enabled;
} EffectSlot;

enum { EFFECT_UNITY = 256, EFFECT_FRAMES = 16 };

typedef struct {
    const EffectSlot *slots;
    unsigned count;
    unsigned gain; // 0 = muted, 256 = unity. An empty audible branch passes dry.
} EffectBranch;

typedef struct {
    const EffectInstance *active;
    size_t count, split; // Branch B starts at split.
    unsigned gain[2];
    int32_t *scratch;
#if COMPUTE_M7
    unsigned attack_listeners; // Active LLFX requiring input peaks or attack events.
    void *aux[2]; // Active owners of the send and return endpoints.
    unsigned raw_input; // At least one active synchronous LLFX borrows RX.
#endif
} EffectRoute;

// Foreground only. Two branches share one post-gate input. A serial route
// mutes branch B. Fully bypassed routes need zero bytes and use RAW THRU
// when the gate and Master are at unity.
int effect_route_bytes(const EffectBranch branches[2], size_t *bytes);

// Storage must be aligned for EffectInstance and remain valid along with the
// instance states. Stop audio before reusing live storage, or prepare separate
// storage and publish with the CPU0 audio IRQ excluded. Failure preserves both
// the previous route and its storage. Slot descriptions may then be discarded.
int effect_route_prepare(EffectRoute *route, const EffectBranch branches[2],
                         void *storage, size_t bytes);

// For one in-place DSP slice of at most EFFECT_FRAMES stereo frames. Input may already occupy tx.
void effect_route_process(const EffectRoute *route, const int32_t *input,
                          int32_t *tx, unsigned frames);
