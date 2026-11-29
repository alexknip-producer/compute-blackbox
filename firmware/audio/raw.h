// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

enum { AUDIO_RATE = 44100, AUDIO_FRAMES = 64, AUDIO_WORDS = 2 * AUDIO_FRAMES,
       HALF_BYTES = AUDIO_WORDS * 4, GAIN_ONE = 1 << 24, RAMP_FRAMES = 128,
       HALF_TICKS = 24000000u * (uint64_t)AUDIO_FRAMES / AUDIO_RATE,
       PAIR_TICKS = HALF_TICKS / 2 };

typedef struct {
    unsigned position;
    int32_t target, gain, increment;
    unsigned remaining;
    unsigned clipped;
} Master;

// Single writer domain: CPU0 audio IRQ, or foreground with IRQs excluded.
void master_set(Master *m, unsigned position);
int master_db_tenths(unsigned position); // 0% is shown separately as MUTE
void raw_transfer(Master *m, const int32_t *rx, int32_t *tx);

typedef enum { RX, TX } Direction;
typedef struct {
    int32_t *pending[2];
    int32_t *previous[2];
    uint32_t since, received_at, transfers, faults;
} DmaPair;

// Active half addresses are sampled from ALNK on each driver callback.
void dma_callback(DmaPair *pair, Master *m, Direction dir, int32_t *half, int bytes,
                  uint32_t ticks, const int32_t *active_rx, const int32_t *active_tx);
