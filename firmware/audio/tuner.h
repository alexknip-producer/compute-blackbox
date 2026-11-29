// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

enum { TUNE_COMPARE = 384, TUNE_LAGS = 320, TUNE_WINDOW = TUNE_COMPARE + TUNE_LAGS };
typedef struct {
    int16_t window[TUNE_WINDOW];
    volatile unsigned count; // frozen when full, until foreground releases the window
    unsigned lag, multiple, center;
    float period;
    float sum, before, previous, previous_score;
    int note, cents;
} Tuner;
void tuner_tap(Tuner *t, const int32_t *rx, unsigned frames);
int tuner_service(Tuner *t);
