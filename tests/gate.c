// SPDX-License-Identifier: GPL-3.0-only
#include "gate.h"
#include "raw.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    int32_t raw[] = {0xff800000, 8388607}, quiet[] = {600, -600}, out[2];
    for (unsigned a = 0; a < GATE_CHOICES; ++a)
        for (unsigned r = 0; r < GATE_CHOICES; ++r) {
            SmartGate gate = {.attack = a, .release = r};
            gate_process(&gate, raw, raw, out, 1);
            assert(out[0] < 0 && out[1] > 0); // attack begins on the current frame
            for (int i = 0; i < 20000; ++i) gate_process(&gate, raw, raw, out, 1);
            assert(out[0] == -8388608 && out[1] == 8388607);
            for (int i = 0; i < 350000; ++i) gate_process(&gate, quiet, raw, out, 1);
            assert(!gate.open && out[0] == 0 && out[1] == 0);
        }
    puts("PASS: 25 independent attack/release combinations, zero-lookahead onset, sidechain, stereo rails and noise closure");
}
