// SPDX-License-Identifier: GPL-3.0-or-later
// Pitschmaschine px_side: delay wet return, 251 samples at 44.1 kHz.
#pragma once
enum { SIDE_TAPS = 273 };
typedef struct {
    float wet[SIDE_TAPS];
    unsigned cursor, filled;
} DelaySide;

static inline __attribute__((always_inline)) float delay_side(DelaySide *s, float wet)
{
    unsigned i = s->cursor;
    float side = s->filled ? .6f * s->wet[i] : 0.f;
    s->wet[i] = wet;
    if (++i == SIDE_TAPS) {
        i = 0;
        s->filled = 1;
    }
    s->cursor = i;
    return side;
}
