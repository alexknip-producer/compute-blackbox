// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

enum { TUNE_A4_DEFAULT=440, TUNE_A4_MIN=415, TUNE_A4_MAX=466 };
enum { TUNE_COMPARE = 384, TUNE_LAGS = 320, TUNE_WINDOW = TUNE_COMPARE + TUNE_LAGS };
typedef struct {
    int16_t window[TUNE_WINDOW];
    volatile unsigned count; // frozen when full, until foreground releases the window
    unsigned lag, multiple, center;
    float period;
    float sum, before, previous, previous_score;
    int note, cents, reference_offset; // Hz relative to concert A
} Tuner;
void tuner_tap(Tuner *t, const int32_t *rx, unsigned frames);
int tuner_service(Tuner *t);
