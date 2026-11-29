// SPDX-License-Identifier: GPL-3.0-only
#include "gate.h"
#include "raw.h"
#include <assert.h>
#include <stdio.h>
#include <math.h>

// A fixed Threshold opens on the current frame, keeps an open note inside
// the hysteresis band, and closes below it after the normal hold.
static void test_manual_thresholds(void)
{
    for (unsigned i = 1; i < GATE_THRESHOLDS; ++i) {
        int db = GATE_MIN_DB + (int)(i - 1) * GATE_STEP_DB;
        double threshold = 8388608.0 * pow(10.0, db / 20.0);
        SmartGate g = {.threshold = i, .floor = 30000};
        int32_t detector[2] = {0, -(int32_t)(threshold * .99)}, input[] = {-40000, 30000}, out[2];
        gate_process(&g, detector, input, out, 1);
        assert(!g.open && !out[0] && !out[1]);
        detector[1] = -(int32_t)(threshold * 1.01);
        gate_process(&g, detector, input, out, 1);
        assert(g.open && out[0] < 0 && out[1] > 0);
        detector[1] = (int32_t)(threshold * .75);
        for (int t = 0; t < 10000; ++t) gate_process(&g, detector, input, out, 1);
        assert(g.open && out[0] == input[0] && out[1] == input[1]);
        detector[1] = (int32_t)(threshold * .5);
        for (int t = 0; t < 160000; ++t) gate_process(&g, detector, input, out, 1);
        assert(!g.open && !out[0] && !out[1]);
    }
}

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
    test_manual_thresholds();
    puts("PASS: 25 manual opening thresholds, internal hysteresis, 25 independent attack/release combinations, zero-lookahead onset, sidechain, stereo rails and noise closure");
}
