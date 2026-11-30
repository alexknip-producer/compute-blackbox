// SPDX-License-Identifier: GPL-3.0-only
// Immutable LIR1 kernels. One complex FFT processes two real audio channels
// (left in the real part, right in the imaginary part) with the same mono IR.
#pragma once
#include <stdint.h>

#define IR_INLINE static inline __attribute__((always_inline))

enum {
    IR_DIRECT = 32,
    IR_SHORT = 512,
    IR_BLOCK = 128,
    IR_LIMIT = 8192,
    IR_EARLY = (IR_SHORT - IR_DIRECT) / IR_DIRECT,
    IR_LATE = (IR_LIMIT - IR_SHORT) / IR_BLOCK
};
typedef struct {
    float r, i;
} IrPair;
typedef struct {
    char magic[4];
    uint16_t version, slot;
    uint32_t bytes, rate, length;
    char name[20];
} LlfxIr;
_Static_assert(sizeof(LlfxIr) == 40, "LIR1 wire layout");
typedef struct {
    float scale;
    int16_t bin[2 * IR_DIRECT];
} IrSmallKernel;
typedef struct {
    float scale;
    int16_t bin[2 * IR_BLOCK];
} IrLargeKernel;
typedef struct {
    const float *direct, *sine;
    const IrSmallKernel *early;
    const IrLargeKernel *late;
    unsigned taps, small, large;
} IrKernel;

IR_INLINE IrKernel ir_kernel(const LlfxIr *ir, const float *sine)
{
    const float *direct = (const float *)(ir + 1);
    unsigned short_len = ir->length < IR_SHORT ? ir->length : IR_SHORT;
    unsigned small = (short_len - 1) / IR_DIRECT;
    unsigned large = (ir->length + IR_BLOCK - 1) / IR_BLOCK;
    large = large > IR_SHORT / IR_BLOCK ? large - IR_SHORT / IR_BLOCK : 0;
    const IrSmallKernel *early = (const IrSmallKernel *)(direct + IR_DIRECT);
    return (IrKernel){direct,    sine,  early, (const IrLargeKernel *)(early + small),
                      short_len, small, large};
}

// Radix-2 transform. The same ROM quarter-wave table serves both FFT sizes.
IR_INLINE void ir_fft(IrPair *x, unsigned n, int inverse, const float *ir_sine)
{
    for (unsigned i = 1, j = 0; i < n; ++i) {
        unsigned bit = n / 2;
        while (j & bit) {
            j ^= bit;
            bit >>= 1;
        }
        j ^= bit;
        if (i < j) {
            IrPair t = x[i];
            x[i] = x[j];
            x[j] = t;
        }
    }
    for (unsigned size = 2; size <= n; size *= 2) {
        for (unsigned j = 0; j < size / 2; ++j) {
            unsigned k = j * (2 * IR_BLOCK / size);
            float cs = k <= 64 ? ir_sine[64 - k] : -ir_sine[k - 64];
            float sn = ir_sine[k <= 64 ? k : 128 - k];
            if (!inverse)
                sn = -sn;
            for (unsigned a = j; a < n; a += size) {
                unsigned b = a + size / 2;
                float r = cs * x[b].r - sn * x[b].i, i = cs * x[b].i + sn * x[b].r;
                x[b] = (IrPair){x[a].r - r, x[a].i - i};
                x[a].r += r;
                x[a].i += i;
            }
        }
    }
}

IR_INLINE void ir_mac(IrPair *sum, IrPair x, float re, float im)
{
    sum->r += x.r * re - x.i * im;
    sum->i += x.r * im + x.i * re;
}

typedef struct {
    IrPair direct[2 * IR_DIRECT], input[IR_DIRECT], output[IR_DIRECT], overlap[IR_DIRECT];
    IrPair history[IR_EARLY][2 * IR_DIRECT], sum[2 * IR_DIRECT];
    unsigned pos, cursor, valid;
} IrHead;

IR_INLINE void ir_head_partition(IrHead *s, IrKernel h, unsigned p)
{
    unsigned b = IR_DIRECT, n = 2 * IR_DIRECT;
    unsigned idx = (s->cursor >= p ? s->cursor : s->cursor + h.small) - p;
    const IrSmallKernel *part = h.early + p;
    const int16_t *v = part->bin;
    float scale = part->scale / n;
    const IrPair *x = s->history[idx];
    ir_mac(s->sum, x[0], v[0] * scale, 0);
    ir_mac(s->sum + b, x[b], v[1] * scale, 0);
    for (unsigned k = 1; k < b; ++k) {
        float re = v[k * 2] * scale, im = v[k * 2 + 1] * scale;
        ir_mac(s->sum + k, x[k], re, im);
        ir_mac(s->sum + n - k, x[n - k], re, -im);
    }
}

IR_INLINE void ir_head_block(IrHead *s, IrKernel h)
{
    unsigned b = IR_DIRECT, n = 2 * IR_DIRECT;
    IrPair *x = s->history[s->cursor];
    for (unsigned k = 0; k < b; ++k) {
        x[k] = s->input[k];
        x[b + k] = (IrPair){0};
    }
    ir_fft(x, n, 0, h.sine);
    ir_head_partition(s, h, 0);
    ir_fft(s->sum, n, 1, h.sine);
    for (unsigned k = 0; k < b; ++k) {
        s->output[k] = (IrPair){s->sum[k].r + s->overlap[k].r, s->sum[k].i + s->overlap[k].i};
        s->overlap[k] = s->sum[k + b];
        s->sum[k] = s->sum[k + b] = (IrPair){0};
    }
    if (s->valid + 1 < h.small)
        ++s->valid;
    if (++s->cursor == h.small)
        s->cursor = 0;
}

IR_INLINE IrPair ir_head_sample(IrHead *s, IrKernel h, IrPair input)
{
    unsigned at = s->pos;
    s->direct[at] = s->direct[at + IR_DIRECT] = input;
    IrPair result = s->output[at];
    const IrPair *latest = s->direct + at + IR_DIRECT;
    unsigned count = h.taps < IR_DIRECT ? h.taps : IR_DIRECT;
    for (unsigned k = 0; k < count; ++k) {
        result.r += latest[-(int)k].r * h.direct[k];
        result.i += latest[-(int)k].i * h.direct[k];
    }
    // Historical partitions are already known at the first sample of
    // this block. Spread them across DMA8 callbacks before its FFT is due.
    unsigned partition = 1 + at / 2;
    if (!(at & 1) && partition <= s->valid)
        ir_head_partition(s, h, partition);
    s->input[at] = input;
    if (++s->pos == IR_DIRECT) {
        s->pos = 0;
        if (h.small)
            ir_head_block(s, h);
    }
    return result;
}

// Block floating-point stereo spectra use two signed 12-bit components in
// three bytes. A scale per FFT keeps quiet tails above the quantization floor.
typedef struct {
    float scale;
    uint8_t pair[2 * IR_BLOCK][3];
} IrSpectrum;
typedef struct {
    IrPair overlap[IR_BLOCK];
    unsigned valid, cursor;
    IrSpectrum history[IR_LATE];
} IrTail;

IR_INLINE void ir_pack(IrSpectrum *dst, const IrPair *x)
{
    float peak = 1.e-20f;
    for (unsigned k = 0; k < 2 * IR_BLOCK; ++k) {
        float r = __builtin_fabsf(x[k].r), i = __builtin_fabsf(x[k].i);
        if (r > peak)
            peak = r;
        if (i > peak)
            peak = i;
    }
    dst->scale = peak / 2047;
    float gain = 2047 / peak;
    for (unsigned k = 0; k < 2 * IR_BLOCK; ++k) {
        float re = x[k].r * gain, im = x[k].i * gain;
        unsigned r = (int)(re + (re < 0 ? -.5f : .5f)), i = (int)(im + (im < 0 ? -.5f : .5f));
        dst->pair[k][0] = r;
        dst->pair[k][1] = ((r >> 8) & 15) | (i << 4);
        dst->pair[k][2] = i >> 4;
    }
}

IR_INLINE IrPair ir_unpack(const uint8_t *p)
{
    int r = p[0] + ((p[1] & 15) << 8), i = (p[1] >> 4) + (p[2] << 4);
    return (IrPair){(r ^ 2048) - 2048, (i ^ 2048) - 2048};
}

typedef struct {
    IrPair block[2 * IR_BLOCK], sum[2 * IR_BLOCK];
    unsigned partition;
} IrWork;

// Start once, accumulate any number of consecutive partitions per dispatch,
// then finish. Only CPU1 touches these histories or transform buffers.
IR_INLINE void ir_tail_start(IrTail *s, IrWork *w, IrKernel h, const int32_t *input, int reset)
{
    if (reset) {
        s->cursor = s->valid = 0;
        for (unsigned k = 0; k < IR_BLOCK; ++k)
            s->overlap[k] = (IrPair){0};
    }
    for (unsigned k = 0; k < IR_BLOCK; ++k) {
        w->block[k] = (IrPair){input[2 * k], input[2 * k + 1]};
        w->block[k + IR_BLOCK] = (IrPair){0};
    }
    ir_fft(w->block, 2 * IR_BLOCK, 0, h.sine);
    ir_pack(&s->history[s->cursor], w->block);
    for (unsigned k = 0; k < 2 * IR_BLOCK; ++k)
        w->sum[k] = (IrPair){0};
    if (s->valid < h.large)
        ++s->valid;
    w->partition = 0;
}

IR_INLINE void ir_tail_accumulate(IrTail *s, IrWork *w, IrKernel h, unsigned end)
{
    unsigned b = IR_BLOCK, n = 2 * IR_BLOCK;
    for (; w->partition < end && w->partition < s->valid; ++w->partition) {
        unsigned p = w->partition;
        unsigned idx = (s->cursor >= p ? s->cursor : s->cursor + h.large) - p;
        const IrSpectrum *x = &s->history[idx];
        const IrLargeKernel *part = h.late + p;
        const int16_t *v = part->bin;
        float scale = x->scale * part->scale / n;
        ir_mac(w->sum, ir_unpack(x->pair[0]), v[0] * scale, 0);
        ir_mac(w->sum + b, ir_unpack(x->pair[b]), v[1] * scale, 0);
        for (unsigned k = 1; k < b; ++k) {
            float re = v[k * 2] * scale, im = v[k * 2 + 1] * scale;
            ir_mac(w->sum + k, ir_unpack(x->pair[k]), re, im);
            ir_mac(w->sum + n - k, ir_unpack(x->pair[n - k]), re, -im);
        }
    }
}

IR_INLINE void ir_tail_finish(IrTail *s, IrWork *w, IrKernel h, float *out)
{
    ir_fft(w->sum, 2 * IR_BLOCK, 1, h.sine);
    for (unsigned k = 0; k < IR_BLOCK; ++k) {
        out[2 * k] = w->sum[k].r + s->overlap[k].r;
        out[2 * k + 1] = w->sum[k].i + s->overlap[k].i;
        s->overlap[k] = w->sum[k + IR_BLOCK];
    }
    if (++s->cursor == h.large)
        s->cursor = 0;
}

#undef IR_INLINE
