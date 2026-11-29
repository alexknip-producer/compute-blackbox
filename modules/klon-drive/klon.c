// SPDX-License-Identifier: GPL-3.0-only
#include "llfx.h"

#ifndef DRIVE_VOICING
#define DRIVE_VOICING 12
#endif

// Klon-style parallel clean and band-limited drive paths. All arithmetic is
// bounded at the 24-bit input rails. Each channel has its own filter memory.
typedef struct {
    int32_t bass[2], tone[2];
} KlonState;

void llfx_process(void *memory, const uint8_t *params, int32_t *stereo, unsigned frames)
{
    KlonState *state = memory;
    int gain = params[0], treble = params[1], level = params[2];
    int drive = 64 + DRIVE_VOICING * gain;
    for (unsigned i = 0; i < 2 * frames; ++i) {
        unsigned ch = i & 1;
        int x = stereo[i] >> 5;
        state->bass[ch] += (x - state->bass[ch]) >> 6;
        int driven = ((x - state->bass[ch]) * drive) >> 6;
        // Continuous two-slope soft knee, followed by symmetric diode rails.
        const int knee = 65536;
        if (driven > knee) driven = knee + ((driven - knee) >> 2);
        if (driven < -knee) driven = -knee + ((driven + knee) >> 2);
        if (driven > 2*knee) driven = 2*knee;
        if (driven < -2*knee) driven = -2*knee;
        int mixed = (x * (100 - gain) + driven * gain) / 100;
        state->tone[ch] += (mixed - state->tone[ch]) >> 2;
        int shaped = state->tone[ch] + ((mixed - state->tone[ch]) * treble) / 50;
        int output = (shaped * level / 50) * 32;
        if (output > 8388607) output = 8388607;
        if (output < -8388608) output = -8388608;
        stereo[i] = output;
    }
}
