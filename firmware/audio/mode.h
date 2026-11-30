// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>
#ifndef COMPUTE_WET
#define COMPUTE_WET 0
#endif
#ifndef COMPUTE_ADAPTIVE
#define COMPUTE_ADAPTIVE 0
#endif

enum { DMA48_64 = 3, DMA48_32, DMA48_16,
#if COMPUTE_ADAPTIVE
       DMA48_8, DMA48_128,
#endif
       MODE_COUNT };
enum { BASELINE = 0, SLOTS = 2,
#if COMPUTE_ADAPTIVE
       MAX_FRAMES = 128
#else
       MAX_FRAMES = 64
#endif
};
typedef struct {
    unsigned rate, frames, words, half_bytes, period_ticks;
} AudioMode;
extern const AudioMode modes[MODE_COUNT];

// One row per hardware mode. Zero skips a mode. The caller supplies physical
// evidence for qualification or provisional budgets for experimental admission.
typedef struct {
    unsigned compatible;             // bit i permits modes[i]
    unsigned worst_ticks[MODE_COUNT]; // DMA boundary through end of service
    unsigned shortest_ticks[MODE_COUNT]; // shortest measured ownership window
} Workload;

int select_mode_limit(const Workload *work, unsigned percent);
int select_mode(const Workload *work);
