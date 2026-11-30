// SPDX-License-Identifier: GPL-3.0-only
#include "tuner.h"
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>

int main(void)
{
    for (int note = 28; note <= 88; ++note) {
        for (int cents = -30; cents <= 30; cents += 30) {
            int ref=cents<0 ? TUNE_A4_MIN : cents>0 ? TUNE_A4_MAX : TUNE_A4_DEFAULT;
            Tuner tuner = {.note = -1, .reference_offset=ref-TUNE_A4_DEFAULT};
            double hz = ref * exp2((note - 69 + cents / 100.) / 12);
            for (int i = 0; tuner.count < TUNE_WINDOW; i += 16) {
                int32_t block[32] = {0};
                for (int j = 0; j < 16; ++j) {
                    double phase = 6.28318530718 * hz * (i+j) / 48000.;
                    block[2*j+1] = (int32_t)(500000 * (sin(phase) + .6 * sin(2*phase)));
                }
                tuner_tap(&tuner, block, 16);
            }
            while (!tuner_service(&tuner)) {}
            assert(tuner.note == note && abs(tuner.cents - cents) <= 3);
        }
    }
    Tuner silent = {.count = TUNE_WINDOW};
    while (!tuner_service(&silent)) {}
    assert(silent.note == -1);
    puts("PASS: chromatic RAW INPUT tuner, detuning, harmonics, silent left slot and silence");
}
