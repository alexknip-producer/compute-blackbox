# SPDX-License-Identifier: GPL-3.0-only
"""Emit a piecewise-linear sine wavefolder for signed 24-bit guitar audio.

ABI 1 has no relocatable tables. A binary decision tree keeps the coefficients
in executable immediates and bounds the work per sample to eight comparisons.
"""
from math import pi, sin

SEGMENTS = 256
STEP = (1 << 24) // SEGMENTS


def output(x):
    return round(0.75 * ((1 << 23) - 1) * sin(1.5 * pi * x / (1 << 23)))


def tree(lo, hi, indent):
    x = -(1 << 23) + lo * STEP
    if hi == lo + 1:
        slope = round((output(x + STEP) - output(x)) * 1024 / STEP)
        print(f"{indent}return {output(x)} + (((x - ({x})) * ({slope})) >> 10);")
        return
    mid = (lo + hi) // 2
    print(f"{indent}if (x < {-(1 << 23) + mid * STEP}) {{")
    tree(lo, mid, indent + "    ")
    print(indent + "}")
    tree(mid, hi, indent)


print('#include "volume.h"')
print('#include "levels.h"')
print('static __attribute__((always_inline)) inline int32_t fold(int32_t x) {')
tree(0, SEGMENTS, '    ')
print('''}
void llfx_process(void *state, const uint8_t *params, int32_t *stereo, unsigned frames)
{
    LlfxVolume *volume = state;
    llfx_volume_set(volume,params[1]);
    int mix = params[0];
    for (unsigned i = 0; i < frames; ++i, stereo += 2) {
        int32_t wet = fold(llfx_mono(stereo));
        stereo[0] += ((wet - stereo[0]) * mix) / 100;
        stereo[1] += ((wet - stereo[1]) * mix) / 100;
        float gain=llfx_volume_tick(volume);
        stereo[0]=llfx_level_clip(stereo[0]*gain);
        stereo[1]=llfx_level_clip(stereo[1]*gain);
    }
}''')
