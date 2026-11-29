// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

enum { MODE_COUNT = 6, BASELINE = 0, MAX_FRAMES = 64, SLOTS = 2 };
typedef struct {
    unsigned rate, frames, words, half_bytes, period_ticks;
} AudioMode;
extern const AudioMode modes[MODE_COUNT];

// Evidence applies to one exact board/build/service workload. A zero worst
// response means no qualifying physical record exists for this mode.
typedef struct {
    unsigned compatible;             // bit i permits modes[i]
    unsigned worst_ticks[MODE_COUNT]; // DMA boundary through end of service
    unsigned shortest_ticks[MODE_COUNT]; // shortest measured ownership window
} Workload;

int select_mode(const Workload *work);
