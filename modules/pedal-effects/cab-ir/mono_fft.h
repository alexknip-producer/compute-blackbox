// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "ir_convolver.h"
#include "llfx.h"

#define INLINE static inline __attribute__((always_inline))

// Convert between packed complex bins and the Hermitian real spectrum.
INLINE void real_bins(IrPair *x, unsigned b, int inverse, const float *sine)
{
    float a = x[0].r, c = x[0].i, scale = inverse ? .5f : 1.f;
    x[0] = (IrPair){(a+c)*scale, (a-c)*scale};
    for (unsigned k=1; k<b/2; ++k) {
        unsigned t = k*(IR_BLOCK/b);
        float sn = -sine[t], cs = inverse ? sine[64-t] : -sine[64-t];
        IrPair lo = x[k], hi = x[b-k];
        float mr = .5f*(lo.r+hi.r), mi = .5f*(lo.i-hi.i);
        float dr = .5f*(lo.r-hi.r), di = .5f*(lo.i+hi.i);
        float r = sn*dr-cs*di, i = cs*dr+sn*di;
        x[k] = (IrPair){mr+r, mi+i};
        x[b-k] = (IrPair){mr-r, i-mi};
    }
    x[b/2].i = -x[b/2].i;
}

// In place real FFT of 2*b samples. The complex FFT takes b even/odd
// sample pairs. DC and Nyquist share bin 0; all other bins are independent.
// The inverse is unnormalized (forward followed by inverse scales by b).
INLINE void real_fft(IrPair *x, unsigned b, int inverse, const float *sine)
{
    if (!inverse) ir_fft(x, b, 0, sine);
    real_bins(x, b, inverse, sine);
    if (inverse) ir_fft(x, b, 1, sine);
}
