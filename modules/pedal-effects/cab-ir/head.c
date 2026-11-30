// SPDX-License-Identifier: GPL-3.0-only
#include "split.h"
#include "mono_fft.h"

typedef struct {
    float direct[2*IR_DIRECT], output[IR_DIRECT], overlap[IR_DIRECT], low, ir_gain;
    IrPair history[IR_EARLY][IR_DIRECT], sum[IR_DIRECT];
    unsigned pos, cursor, valid;
} Cabinet;
_Static_assert(sizeof(Cabinet) == 4628, "manifest state_bytes");

// The first factory release stored the original WAV gain. LIR1 validates the
// entire file CRC before binding it. Recognize just those six exact images on
// reset. Each factor is 0.99 / sum(abs(original WAV taps)), as in ir.py.
INLINE float factory_gain(const LlfxIr *resource)
{
    uint32_t crc;
    __builtin_memcpy(&crc,(const uint8_t *)resource + resource->bytes - 4,sizeof crc);
    if (crc == 0x52c9602eu) return 0.01221377297f; // 1960A
    if (crc == 0x0497ed66u) return 0.01060414102f; // 1960V
    if (crc == 0xb5aa1e8bu) return 0.01301346516f; // 212modern
    if (crc == 0xa75e8394u) return 0.01115940674f; // Atlanta
    if (crc == 0xaa061036u) return 0.2083846324f; // Recto
    if (crc == 0xffa2c6f7u) return 0.007626316386f; // SVT
    return 1.f;
}

INLINE void partition(Cabinet *s, IrKernel ir, unsigned p)
{
    unsigned index = s->cursor >= p ? s->cursor-p : s->cursor+ir.small-p;
    const IrPair *x = s->history[index];
    const IrSmallKernel *h = &ir.early[p];
    float scale = h->scale/IR_DIRECT;
    s->sum[0].r += x[0].r*(h->bin[0]*scale);
    s->sum[0].i += x[0].i*(h->bin[1]*scale);
    for (unsigned k=1; k<IR_DIRECT; ++k)
        ir_mac(s->sum+k,x[k],h->bin[2*k]*scale,h->bin[2*k+1]*scale);
}

INLINE void finish_block(Cabinet *s, IrKernel ir)
{
    IrPair *x = s->history[s->cursor];
    for (unsigned k=0; k<IR_DIRECT/2; ++k) {
        x[k] = (IrPair){s->direct[2*k],s->direct[2*k+1]};
        x[k+IR_DIRECT/2] = (IrPair){0};
    }
    real_fft(x,IR_DIRECT,0,ir.sine);
    partition(s,ir,0);
    real_fft(s->sum,IR_DIRECT,1,ir.sine);
    for (unsigned k=0; k<IR_DIRECT/2; ++k) {
        IrPair y = s->sum[k], tail = s->sum[k+IR_DIRECT/2];
        s->output[2*k] = y.r+s->overlap[2*k];
        s->output[2*k+1] = y.i+s->overlap[2*k+1];
        s->overlap[2*k] = tail.r;
        s->overlap[2*k+1] = tail.i;
        s->sum[k] = s->sum[k+IR_DIRECT/2] = (IrPair){0};
    }
    if (s->valid+1 < ir.small) ++s->valid;
    if (++s->cursor == ir.small) s->cursor=0;
}

INLINE int32_t pcm24(float v)
{
    return v >= 8388607.f ? 8388607 : v <= -8388608.f ? -8388608 : (int32_t)v;
}

void llfx_head(void *state, const LlfxHeadContext *ctx, int32_t *pcm, unsigned frames)
{
    Cabinet *s = state;
    if (ctx->reset) {
        s->pos = s->cursor = s->valid = 0;
        s->low = 0;
        s->ir_gain = factory_gain(ctx->resource);
        for (unsigned i=0; i<IR_DIRECT; ++i) {
            s->direct[i] = s->direct[i+IR_DIRECT] = s->output[i] = s->overlap[i] = 0;
            s->sum[i] = (IrPair){0};
        }
    }
    IrKernel ir = ir_kernel(ctx->resource,ctx->constants);
    const uint8_t *p = ctx->parameters;
    unsigned hz = p[4]+256u*p[5];
    float w = hz*(6.28318530718f/48000.f), alpha = w/(1.f+w);
    float gain = (p[2]*.01f)*s->ir_gain;
    unsigned count = ir.taps < IR_DIRECT ? ir.taps : IR_DIRECT;
    if (!hz) s->low = 0;
    for (unsigned i=0; i<frames; ++i, pcm+=2) {
        unsigned at = s->pos;
        float *latest = s->direct+at+IR_DIRECT;
        s->direct[at] = *latest = llfx_mono(pcm);
        float y = s->output[at];
        for (unsigned k=0; k<count; ++k) y += latest[-(int)k]*ir.direct[k];
        // Finish the history MACs in the first three DMA8 slices.
        // The last slice already runs both real FFTs and partition zero.
        unsigned lane = at & 7;
        unsigned pidx = 1 + 5*(at >> 3) + lane;
        if (lane < 5 && pidx <= s->valid) partition(s,ir,pidx);
        if (++s->pos == IR_DIRECT) {
            s->pos = 0;
            if (ir.small) finish_block(s,ir);
        }
        if (p[6] && ctx->tail) y += ctx->tail[2*i];
        if (hz) {
            s->low += alpha*(y-s->low);
            y -= s->low;
        }
        pcm[0] = pcm[1] = pcm24(y*gain);
    }
}
