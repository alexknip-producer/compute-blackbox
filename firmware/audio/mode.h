// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

enum { DMA48_64 = 3, DMA48_32, DMA48_16 };
enum { MODE_COUNT = 6, BASELINE = 0, MAX_FRAMES = 64, SLOTS = 2 };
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

int select_mode(const Workload *work);
