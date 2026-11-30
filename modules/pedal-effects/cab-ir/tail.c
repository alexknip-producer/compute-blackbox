// SPDX-License-Identifier: GPL-3.0-only
#include "split.h"
#include "mono_fft.h"

// Same packed DC/Nyquist layout as the immutable LIR1 partitions.
// Signed 16-bit bins save unpacking work and retain quiet reflections.
typedef struct {
    float scale;
    int16_t bin[2*IR_BLOCK];
} Spectrum;
typedef struct {
    Spectrum history[IR_LATE];
    IrPair work[IR_BLOCK];
    float overlap[IR_BLOCK];
    unsigned cursor, valid, partition;
} CabinetTail;
_Static_assert(sizeof(CabinetTail) == 32508, "manifest tail state_bytes");

INLINE void start(CabinetTail *s, IrKernel ir, const LlfxTailJob *job)
{
    if (job->reset) {
        s->cursor = s->valid = 0;
        for (unsigned k=0; k<IR_BLOCK; ++k) s->overlap[k]=0;
    }
    for (unsigned k=0; k<IR_BLOCK/2; ++k) {
        s->work[k]=(IrPair){llfx_mono(job->input+4*k),llfx_mono(job->input+4*k+2)};
        s->work[k+IR_BLOCK/2]=(IrPair){0};
    }
    real_fft(s->work,IR_BLOCK,0,ir.sine);
    Spectrum *dst = &s->history[s->cursor];
    float peak = 1.e-20f;
    for (unsigned k=0; k<IR_BLOCK; ++k) {
        float r=__builtin_fabsf(s->work[k].r), i=__builtin_fabsf(s->work[k].i);
        if (r>peak) peak=r;
        if (i>peak) peak=i;
    }
    dst->scale = peak*(1.f/32767);
    float gain = 32767.f/peak;
    for (unsigned k=0; k<IR_BLOCK; ++k) {
        float r=s->work[k].r*gain, i=s->work[k].i*gain;
        dst->bin[2*k]=(int)(r+(r<0 ? -.5f : .5f));
        dst->bin[2*k+1]=(int)(i+(i<0 ? -.5f : .5f));
        s->work[k]=(IrPair){0};
    }
    if (s->valid<ir.large) ++s->valid;
    s->partition=0;
}

void llfx_tail(void *state, const LlfxTailJob *job)
{
    CabinetTail *s=state;
    IrKernel ir=ir_kernel(job->resource,job->constants);
    if (!ir.large) {
        if (job->end==4)
            for (unsigned i=0; i<2*IR_BLOCK; ++i) job->output[i]=0;
        return;
    }
    if (!job->begin) start(s,ir,job);
    unsigned end=(ir.large*job->end+3)/4;
    while (s->partition<end && s->partition<s->valid) {
        unsigned p=s->partition++;
        unsigned index=s->cursor>=p ? s->cursor-p : s->cursor+ir.large-p;
        const Spectrum *x=&s->history[index];
        const IrLargeKernel *h=&ir.late[p];
        float scale=x->scale*h->scale/IR_BLOCK;
        s->work[0].r += (x->bin[0]*h->bin[0])*scale;
        s->work[0].i += (x->bin[1]*h->bin[1])*scale;
        for (unsigned k=1; k<IR_BLOCK; ++k)
            ir_mac(s->work+k,(IrPair){x->bin[2*k],x->bin[2*k+1]},
                   h->bin[2*k]*scale,h->bin[2*k+1]*scale);
    }
    if (job->end!=4) return;
    real_fft(s->work,IR_BLOCK,1,ir.sine);
    for (unsigned k=0; k<IR_BLOCK/2; ++k) {
        float a=s->work[k].r+s->overlap[2*k], b=s->work[k].i+s->overlap[2*k+1];
        job->output[4*k]=job->output[4*k+1]=a;
        job->output[4*k+2]=job->output[4*k+3]=b;
        s->overlap[2*k]=s->work[k+IR_BLOCK/2].r;
        s->overlap[2*k+1]=s->work[k+IR_BLOCK/2].i;
    }
    if (++s->cursor==ir.large) s->cursor=0;
}
