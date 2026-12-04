// SPDX-License-Identifier: GPL-3.0-only
#include "split.h"
#include "mono_fft.h"

_Static_assert(IR_DIRECT == 32, "32-pair head FFT");

typedef union {
    IrPair bins[IR_DIRECT];
    float pcm[2*IR_DIRECT];
} HeadBlock;

typedef struct {
    float direct[2*IR_DIRECT], overlap[IR_DIRECT], low, ir_gain;
    HeadBlock history[IR_EARLY];
    IrPair sum[IR_DIRECT];
    unsigned pos, cursor, valid;
} Cabinet;
_Static_assert(sizeof(Cabinet) == 4500, "manifest state_bytes");

// Match both shipped encodings. Original WAV-level images also need the
// importer's L1 scale. Makeup was measured after RITMIK on dry guitar.
INLINE float factory_gain(const LlfxIr *resource)
{
    uint32_t crc;
    __builtin_memcpy(&crc,(const uint8_t *)resource + resource->bytes - 4,sizeof crc);
    // 1960A, +6.7 dB
    if (crc == 0x596b249au) return 2.1627185f;
    if (crc == 0x52c9602eu) return 0.01221377297f * 2.1627185f;
    // 1960V, +5.4 dB
    if (crc == 0xba0b2a2eu) return 1.8620871f;
    if (crc == 0x0497ed66u) return 0.01060414102f * 1.8620871f;
    // 212modern, +7.3 dB
    if (crc == 0x6baa72c7u) return 2.3173946f;
    if (crc == 0xb5aa1e8bu) return 0.01301346516f * 2.3173946f;
    // Atlanta, +5.5 dB
    if (crc == 0x8222c4a4u) return 1.8836491f;
    if (crc == 0xa75e8394u) return 0.01115940674f * 1.8836491f;
    // Recto, +4.9 dB
    if (crc == 0x8dcb024fu) return 1.7579236f;
    if (crc == 0xaa061036u) return 0.2083846324f * 1.7579236f;
    // SVT, +8.8 dB
    if (crc == 0xb59f4ed9u) return 2.7542287f;
    if (crc == 0xffa2c6f7u) return 0.007626316386f * 2.7542287f;
    return .5f; // Custom LIR1 coefficients define the transfer at Volume 100%.
}

static __attribute__((noinline)) void partition(Cabinet *s, const IrSmallKernel *early, unsigned small, unsigned p)
{
    unsigned index = s->cursor >= p ? s->cursor-p : s->cursor+small-p;
    const IrPair *x = s->history[index].bins;
    const IrSmallKernel *h = early+p;
    float scale = h->scale/IR_DIRECT;
    s->sum[0].r += x[0].r*(h->bin[0]*scale);
    s->sum[0].i += x[0].i*(h->bin[1]*scale);
    // Keep spectral loads scalar. Passing an IrPair by value makes the
    // pi32v2 compiler reconstruct both floats with byte loads in this loop.
    for (unsigned k=1; k<IR_DIRECT; ++k) {
        float re = h->bin[2*k]*scale, im = h->bin[2*k+1]*scale;
        float xr = x[k].r, xi = x[k].i;
        s->sum[k].r += xr*re - xi*im;
        s->sum[k].i += xr*im + xi*re;
    }
}

// Reverse the low three bits, then address one group of four butterflies.
INLINE unsigned radix4_offset(unsigned i)
{
    return ((i & 1) << 4) | ((i & 2) << 2) | (i & 4);
}

// The forward transform has only 16 nonzero complex pairs. Fuse input
// permutation and the size-2/4 butterflies, omitting the zero half.
INLINE void forward_start(IrPair *x, const float *input, unsigned first, unsigned end)
{
    for (unsigned i=first; i<end; ++i) {
        unsigned base = radix4_offset(i);
        float ar=input[2*i], ai=input[2*i+1], br=input[2*i+16], bi=input[2*i+17];
        x[base]   = (IrPair){ar+br, ai+bi};
        x[base+1] = (IrPair){ar+bi, ai-br};
        x[base+2] = (IrPair){ar-br, ai-bi};
        x[base+3] = (IrPair){ar-bi, ai+br};
    }
}

// Both directions use the same three remaining DIT stages.
static __attribute__((noinline)) void fft_stages(IrPair *x, const float *sine, int inverse)
{
    unsigned step=32;
    for (unsigned half=4; half<=16; half*=2, step/=2) {
        for (unsigned j=0; j<half; ++j) {
            unsigned k=j*step;
            float cs=k<=64 ? sine[64-k] : -sine[k-64];
            float sn=sine[k<=64 ? k : 128-k];
            if (!inverse) sn=-sn;
            for (unsigned i=j; i<32; i+=2*half) {
                IrPair a=x[i], b=x[i+half];
                float r=cs*b.r-sn*b.i, v=cs*b.i+sn*b.r;
                x[i]=(IrPair){a.r+r,a.i+v};
                x[i+half]=(IrPair){a.r-r,a.i-v};
            }
        }
    }
}

// The oldest input spectrum has already contributed its last partition.
// Use that slot for bit-reversed radix-4 output, avoiding an in-place shuffle.
INLINE void inverse_start(IrPair *x, const IrPair *bins)
{
    for (unsigned i=0; i<8; ++i) {
        unsigned base = radix4_offset(i);
        IrPair a=bins[i], b=bins[i+16], c=bins[i+8], d=bins[i+24];
        float ar=a.r+b.r, ai=a.i+b.i, br=a.r-b.r, bi=a.i-b.i;
        float cr=c.r+d.r, ci=c.i+d.i, dr=c.r-d.r, di=c.i-d.i;
        x[base]   = (IrPair){ar+cr,ai+ci};
        x[base+1] = (IrPair){br-di,bi+dr};
        x[base+2] = (IrPair){ar-cr,ai-ci};
        x[base+3] = (IrPair){br+di,bi-dr};
    }
}

static __attribute__((noinline)) void head_bins(IrPair *x, int inverse, const float *sine)
{
    real_bins(x,IR_DIRECT,inverse,sine);
}

INLINE void finish_block(Cabinet *s, IrKernel ir)
{
    IrPair *x = s->history[s->cursor].bins;
    fft_stages(x,ir.sine,0);
    head_bins(x,0,ir.sine);
    partition(s,ir.early,ir.small,0);
    head_bins(s->sum,1,ir.sine);
    if (++s->cursor == ir.small) s->cursor=0;
    IrPair *time=s->history[s->cursor].bins;
    inverse_start(time,s->sum);
    fft_stages(time,ir.sine,1);
    for (unsigned k=0; k<IR_DIRECT/2; ++k) {
        IrPair y = time[k], tail = time[k+IR_DIRECT/2];
        time[k] = (IrPair){y.r+s->overlap[2*k], y.i+s->overlap[2*k+1]};
        s->overlap[2*k] = tail.r;
        s->overlap[2*k+1] = tail.i;
        s->sum[k] = s->sum[k+IR_DIRECT/2] = (IrPair){0};
    }
    if (s->valid+1 < ir.small) ++s->valid;
}

// Four consecutive outputs share each coefficient and three input samples.
// Each accumulator still visits the taps in order, starting at its FFT return.
static __attribute__((noinline)) void fir4(float *out, const float *latest,
                                           const float *tap, unsigned count)
{
    float y0=out[0], y1=out[1], y2=out[2], y3=out[3];
    float b=latest[1], c=latest[2], d=latest[3];
    for (unsigned k=0; k<count; ++k) {
        float a=latest[-(int)k], h=tap[k];
        y0+=a*h; y1+=b*h; y2+=c*h; y3+=d*h;
        d=c; c=b; b=a;
    }
    out[0]=y0; out[1]=y1; out[2]=y2; out[3]=y3;
}

// Complete at most five old partitions in each of the first three DMA8
// slices. This leaves the final slice for the current spectrum and inverse.
INLINE unsigned partitions_due(unsigned frames)
{
    unsigned lane = frames & 7;
    return 5*(frames >> 3) + (lane < 5 ? lane : 5);
}

INLINE int32_t pcm24(float v)
{
    return llfx_audio_sample(v);
}

void llfx_head(void *state, const LlfxHeadContext *ctx, int32_t *pcm, unsigned frames)
{
    Cabinet *s = state;
    if (ctx->reset) {
        s->pos = s->cursor = s->valid = 0;
        s->low = 0;
        s->ir_gain = factory_gain(ctx->resource);
        for (unsigned i=0; i<IR_DIRECT; ++i) {
            s->direct[i] = s->direct[i+IR_DIRECT] = s->overlap[i] = 0;
            s->history[0].pcm[i] = 0;
            s->sum[i] = (IrPair){0};
        }
    }
    IrKernel ir = ir_kernel(ctx->resource,ctx->constants);
    const uint8_t *p = ctx->parameters;
    unsigned hz = p[2]+256u*p[3];
    float w = hz*(6.28318530718f/48000.f), alpha = w/(1.f+w);
    float gain = (p[1]*.02f)*s->ir_gain;
    const int32_t *raw = p[5]==2 ? llfx_raw_input(p) : 0;
    unsigned count = ir.taps < IR_DIRECT ? ir.taps : IR_DIRECT;
    if (!hz) s->low = 0;
    for (unsigned i=0; i<frames;) {
        unsigned at=s->pos, n=IR_DIRECT-at;
        if (n>frames-i) n=frames-i;
        HeadBlock *block=&s->history[s->cursor];
        float *latest=s->direct+IR_DIRECT+at, *out=block->pcm+at;
        for (unsigned j=0; j<n; ++j) latest[j]=llfx_mono(pcm+2*j);

        unsigned j=0;
        for (; j+4<=n; j+=4) fir4(out+j,latest+j,ir.direct,count);
        for (; j<n; ++j) {
            float y=out[j];
            for (unsigned k=0; k<count; ++k) y+=latest[(int)j-(int)k]*ir.direct[k];
            out[j]=y;
        }
        // Mirror after computing the group. The first output can still need
        // the oldest samples beneath later positions in the same group.
        for (j=0; j<n; ++j) {
            s->direct[at+j]=latest[j];
            float y=out[j];
            if (p[4] && ctx->tail) y+=ctx->tail[2*(i+j)];
            if (hz) {
                s->low+=alpha*(y-s->low);
                y-=s->low;
            }
            int32_t wet=pcm24(y*gain);
            if (p[5]==2) pcm[2*j]=raw ? llfx_raw_input_sample(raw,i+j,0) : 0;
            else if (!p[5]) pcm[2*j]=wet;
            pcm[2*j+1]=wet;
        }
        s->pos=at+n;
        unsigned due=partitions_due(s->pos);
        if (due>s->valid) due=s->valid;
        for (unsigned part=partitions_due(at)+1; part<=due; ++part)
            partition(s,ir.early,ir.small,part);
        // At frame 24 the first four groups have all their input. Their
        // destinations (pairs 0..3, 8..11, 16..19, 24..27) are now free.
        // Leave the remaining returns intact until the last frame is read.
        unsigned first=at<24 ? 0 : 4;
        unsigned end=s->pos==IR_DIRECT ? 8 : s->pos>=24 ? 4 : 0;
        if (ir.small && first<end)
            forward_start(block->bins,s->direct,first,end);
        if (s->pos==IR_DIRECT) {
            s->pos=0;
            if (ir.small) finish_block(s,ir);
            else {
                for (unsigned k=0;k<IR_DIRECT;++k) block->pcm[k]=0;
            }
        }
        pcm+=2*n;
        i+=n;
    }
}
