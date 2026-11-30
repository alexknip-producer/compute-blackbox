// SPDX-License-Identifier: GPL-3.0-only
#include "split.h"
#include "ir_convolver.h"

typedef struct {
    IrHead head;
    IrPair low;
} Cabinet;
_Static_assert(sizeof(Cabinet) <= 9504, "CAB head exceeds the manifest");

static inline int32_t pcm24(float v)
{
    if (v >= 8388607.f)
        return 8388607;
    if (v <= -8388608.f)
        return -8388608;
    return (int32_t)v;
}

void llfx_head(void *state, const LlfxHeadContext *ctx, int32_t *pcm, unsigned frames)
{
    Cabinet *s = state;
    if (ctx->reset) {
        // Invalidate large FFT histories by count. Only clear the short
        // delay lines that could otherwise feed the first few samples.
        s->head.pos = s->head.cursor = s->head.valid = 0;
        for (unsigned i = 0; i < 2 * IR_DIRECT; ++i)
            s->head.direct[i] = s->head.sum[i] = (IrPair){0};
        for (unsigned i = 0; i < IR_DIRECT; ++i)
            s->head.output[i] = s->head.overlap[i] = (IrPair){0};
        s->low = (IrPair){0};
    }
    IrKernel ir = ir_kernel(ctx->resource, ctx->constants);
    const uint8_t *p = ctx->parameters;
    unsigned hz = p[4] + 256u * p[5];
    float w = hz * (6.28318530718f / 48000.f), alpha = w / (1 + w);
    float gain = p[2] * .01f;
    for (unsigned i = 0; i < frames; ++i) {
        IrPair input = {pcm[2 * i], pcm[2 * i + 1]};
        IrPair y = ir_head_sample(&s->head, ir, input);
        if (p[6] && ctx->tail) {
            y.r += ctx->tail[2 * i];
            y.i += ctx->tail[2 * i + 1];
        }
        if (hz) {
            s->low.r += alpha * (y.r - s->low.r);
            s->low.i += alpha * (y.i - s->low.i);
            y.r -= s->low.r;
            y.i -= s->low.i;
        } else
            s->low = (IrPair){0};
        pcm[2 * i] = pcm24(y.r * gain);
        pcm[2 * i + 1] = pcm24(y.i * gain);
    }
}
