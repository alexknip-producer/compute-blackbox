// SPDX-License-Identifier: GPL-3.0-only
#include "llfx.h"
#include "levels.h"

#define INLINE static inline __attribute__((always_inline))
#include "../../ettorebox/math.h"
_Static_assert(LLFX_SAMPLE_RATE == 48000, "48 kHz mono");
enum { MAX_N=1024, COPY_WORK=16, FFT_WORK=8, MASK_WORK=4, INSTALL_WORK=16 };
// Packed ABI 1.4 coordinates in module.json. Both visible RESOLUTION
// controls have their own stored value when moving between engines.
enum { P_MODE, P_DECAY, P_FFT_SIZE, P_THRESHOLD, P_INSTABILITY, P_RATE,
       P_SMEAR, P_PHASE, P_WET, P_DRY, P_BAND_COUNT, P_COMPETITION, P_RECONSTRUCTION };
enum { SUBTRACT, DECODE, RESYNTH, DISSOLVE, INVERSE, BANDGATE };
enum { START, COPY, FORWARD, MASK, INVERSE_FFT, INSTALL, PART_COPY, PART_FFT, PART_SAVE };
typedef struct { float re, im; } Complex;
typedef struct {
    float floor;
    Complex held, smooth;
    unsigned stamp;
} Bin;
typedef struct {
    float decay, threshold, instability, smear, phase;
    float memory, noiseUp, noiseDown;
    unsigned mode;
} Controls;
INLINE float minf(float a,float b) { return a<b ? a : b; }
INLINE float maxf(float a,float b) { return a>b ? a : b; }
INLINE float unit(float x) { return minf(1.f,maxf(0.f,x)); }
INLINE Complex product(Complex a, Complex b) {
    return (Complex){a.re*b.re-a.im*b.im,a.im*b.re+a.re*b.im};
}
INLINE float magnitude(Complex x) {
    float a=__builtin_fabsf(x.re), b=__builtin_fabsf(x.im);
    return maxf(a,b)+.375f*minf(a,b);
}
INLINE uint32_t hash(uint32_t x) {
    x^=x>>16; x*=0x21f0aaadu; x^=x>>15; x*=0x735a2d97u;
    return x^(x>>15);
}
INLINE float uniform(uint32_t x) { return (x>>8)*(1.f/16777216.f); }
// Natural to bit-reversed index. The transform consumes and returns its
// butterflies in opposite orders, so only the bin loop needs this mapping.
INLINE unsigned reversed(unsigned k,unsigned shift) {
    k=((k&0x5555u)<<1)|((k>>1)&0x5555u);
    k=((k&0x3333u)<<2)|((k>>2)&0x3333u);
    k=((k&0x0f0fu)<<4)|((k>>4)&0x0f0fu);
    return (((k&255u)<<8)|(k>>8))>>shift;
}

#include "causal_fir.h"
typedef struct {
    float history[2*MAX_N], kernel[HEAD], sine[MAX_N/4+1];
    Complex fft[MAX_N];
    Bin bins[MAX_N/2+1];
    LateFir fir;
    Controls c;
    float energy, norm, invN;
    unsigned n, initialized, pos, clock, start, last, snapshot, phaseClock, sineCount;
    unsigned stage, cursor, half, stride, shift, sweep, resetBins;
} Spectrum;

INLINE float sinAt(const Spectrum *s,unsigned p) {
    unsigned i=p&255u;
    float v=s->sine[(p&256u) ? 256u-i : i];
    return (p&512u) ? -v : v;
}
INLINE Complex rotation(const Spectrum *s,unsigned p) {
    return (Complex){sinAt(s,p+256),sinAt(s,p)};
}
INLINE void begin(Spectrum *s,const uint8_t *p) {
    unsigned res=p[P_FFT_SIZE]&3, n=128u<<res;
    s->resetBins=s->n!=n || (p[P_MODE]==RESYNTH && s->c.mode!=RESYNTH);
    s->n=n;
    s->invN=1.f/n;
    s->shift=9-res;
    s->snapshot=s->pos+n-1; // oldest sample; copy faster than the write head
    s->cursor=0;
    s->energy=0;
    unsigned dt=s->clock-s->last;
    s->last=s->start=s->clock;
    Controls *c=&s->c;
    c->mode=p[P_MODE]; c->decay=p[P_DECAY]*.01f; c->threshold=p[P_THRESHOLD]*.01f;
    c->instability=p[P_INSTABILITY]*.01f; c->smear=p[P_SMEAR]*.01f; c->phase=p[P_PHASE]*.01f;
    // Q16 epoch clock, wrapping naturally. RATE governs particle lifetime.
    s->phaseClock += dt*(2u+p[P_RATE]*p[P_RATE]/160u);
    float memoryFrames=22000.f*c->smear*c->smear;
    c->memory=dt/(dt+memoryFrames+1.e-6f);
    c->noiseUp=dt/(dt+13000.f);
    c->noiseDown=dt/(dt+1700.f);
    s->stage=COPY;
}

// Each butterfly reads both operands before writing. DIF forward emits
// reversed bins. DIT inverse returns h[0..N-1] in causal tap order.
INLINE void butterflies(Spectrum *s,int inverse) {
    unsigned h=s->half;
    for (unsigned j=s->cursor; j<s->cursor+FFT_WORK; ++j) {
        unsigned offset=j&(h-1), a=2*(j-offset)+offset, b=a+h;
        Complex u=s->fft[a], v=s->fft[b], w=rotation(s,offset*s->stride);
        if (inverse) v=product(v,w);
        Complex diff={u.re-v.re,u.im-v.im};
        s->fft[a]=(Complex){u.re+v.re,u.im+v.im};
        if (!inverse) { w.im=-w.im; diff=product(diff,w); }
        s->fft[b]=diff;
    }
    s->cursor+=FFT_WORK;
    if (s->cursor!=s->n/2) return;
    s->cursor=0;
    if (inverse) {
        s->half*=2; s->stride/=2;
        if (s->half==s->n) { s->stage=INSTALL; s->sweep=0; }
    } else {
        s->half/=2; s->stride*=2;
        if (!s->half) s->stage=MASK;
    }
}

INLINE float quant(float v,float step) {
    float scaled=v/step;
    return (int)(scaled+(v<0 ? -.5f : .5f))*step;
}
// Limit the complex ratio when the analysis bin is near a spectral zero.
// Both coordinates share one gain, preserving the reconstructed angle.
INLINE Complex ratio(Complex target,Complex input) {
    float den=input.re*input.re+input.im*input.im+1.e-16f;
    Complex z={target.re*input.re+target.im*input.im,
               target.im*input.re-target.re*input.im};
    float gain=1.f/maxf(den,.45f*magnitude(z));
    return (Complex){z.re*gain,z.im*gain};
}
INLINE Complex maskBin(Spectrum *s,unsigned k,Complex x) {
    Controls c=s->c;
    Bin *b=&s->bins[k];
    float mag=magnitude(x), band=2.f*k*s->invN;
    unsigned group=k/4;
    // Stagger the epochs of neighboring groups to avoid global synchronous gates.
    unsigned stamp=(s->phaseClock+(hash(group)&65535u))>>16;
    uint32_t fixed=hash(k+0x9e37u);
    uint32_t event=hash(k+stamp*701u), cluster=hash(group+stamp*983u);
    float random=.60f*uniform(event)+.40f*uniform(cluster);
    float pick=uniform(fixed)+c.instability*(random-uniform(fixed));
    float staticAngle=uniform(hash(fixed^0xcab5u));
    float signedRand=2.f*(staticAngle+c.instability*(uniform(hash(event^0xcab5u))-staticAngle))-1.f;
    float floor=s->resetBins ? .65f*mag : b->floor;
    floor+=(mag-floor)*(mag>floor ? c.noiseUp : c.noiseDown);
    b->floor=floor;
    Complex m={1.f,0.f};
    if (c.mode==SUBTRACT || c.mode==INVERSE) {
        float noise=(floor+.07f*s->norm)*(.4f+3.1f*c.threshold);
        float gain=unit(1.f-noise*(.65f+.9f*pick)/(mag+1.e-9f));
        float survivor=unit((pick-.73f)*7.f);
        m.re=gain+(1.f-gain)*(.012f+.81f*survivor);
    } else if (c.mode==DECODE) {
        float step=maxf(1.e-7f,s->norm*(.08f+1.9f*c.decay)*
                        (.24f+2.8f*band*band)*(.6f+.8f*pick));
        Complex decoded={quant(x.re,step),quant(x.im,step)};
        m=ratio(decoded,x);
        float keep=unit(4.f*(mag/(s->norm+1.e-7f)+.60f*pick-
                              c.threshold*(.22f+1.65f*band)));
        m.re*=keep; m.im*=keep;
    } else if (c.mode==RESYNTH) {
        // Keep the complex coefficient in a stationary reference frame during
        // a hold. Rotate it back to this snapshot before computing its ratio.
        unsigned pos=(s->start*k)*(MAX_N/s->n);
        Complex carrier=rotation(s,pos);
        unsigned holdStamp=stamp>>(fixed&1u);
        if (s->resetBins || b->stamp!=holdStamp || c.decay<.001f) {
            Complex demod={carrier.re,-carrier.im};
            b->held=product(x,demod);
            b->stamp=holdStamp;
        }
        m=ratio(product(b->held,carrier),x);
        float keep=unit((pick+.22f*mag/(mag+s->norm+1.e-7f)-.78f*c.threshold)*5.f);
        m.re*=keep; m.im*=keep;
    } else {
        float salience=mag/(mag+s->norm+1.e-7f);
        float cutoff=.02f+c.decay*(.77f+.23f*c.threshold);
        m.re=unit((pick+.13f*salience-cutoff)*13.f);
    }
    float angle=c.phase*(.35f+.65f*c.instability)*signedRand;
    m=product(m,rotation(s,(unsigned)(int)(480.f*angle)));
    // A convex complex-mask mix makes the neutral mask exactly (1,0).
    m.re=1.f+c.decay*(m.re-1.f); m.im*=c.decay;
    if (!k || 2*k==s->n) m.im=0;
    if (s->resetBins) b->smooth=m;
    else {
        b->smooth.re+=c.memory*(m.re-b->smooth.re);
        b->smooth.im+=c.memory*(m.im-b->smooth.im);
    }
    return b->smooth;
}

// No audio waits on a transform. Each sample advances a bounded work slice.
INLINE void advance(Spectrum *s,const uint8_t *p) {
    if (s->sineCount<=256) {
        unsigned end=s->sineCount+8;
        for (;s->sineCount<end && s->sineCount<=256;++s->sineCount) {
            float a=s->sineCount*.0061359231515f, a2=a*a;
            s->sine[s->sineCount]=a*(1.f+a2*(-1.f/6+a2*(1.f/120+
                                     a2*(-1.f/5040+a2*(1.f/362880-a2/39916800)))));
        }
        if (s->sineCount==257) s->sine[256]=1.f;
        return;
    }
    if (s->fir.rootCount<PART) {
        unsigned end=s->fir.rootCount+4;
        for (;s->fir.rootCount<end;++s->fir.rootCount)
            s->fir.root[s->fir.rootCount]=rotation(s,s->fir.rootCount*(MAX_N/HEAD));
        return;
    }
    if (s->stage==START) begin(s,p);
    unsigned n=s->n, j=s->cursor;
    if (s->stage==COPY) {
        for (unsigned i=j;i<j+COPY_WORK;++i) {
            float sample=s->history[(s->snapshot-i)&(MAX_N-1)];
            float window=.5f-.5f*sinAt(s,256+i*(MAX_N/n));
            float y=sample*window;
            s->fft[i]=(Complex){y,0.f};
            s->energy+=y*y;
        }
        s->cursor+=COPY_WORK;
        if (s->cursor==n) {
            // RMS magnitude per DFT bin (Parseval). No division by a silent bin.
            s->norm=eb_sqrtf(s->energy);
            s->half=n/2; s->stride=MAX_N/n; s->cursor=0; s->stage=FORWARD;
        }
    } else if (s->stage==FORWARD || s->stage==INVERSE_FFT) {
        butterflies(s,s->stage==INVERSE_FFT);
    } else if (s->stage==MASK) {
        for (unsigned k=j;k<j+MASK_WORK && k<=n/2;++k) {
            unsigned a=reversed(k,s->shift);
            Complex m=maskBin(s,k,s->fft[a]);
            s->fft[a]=m;
            if (k && 2*k!=n)
                s->fft[reversed(n-k,s->shift)]=(Complex){m.re,-m.im};
        }
        s->cursor+=MASK_WORK;
        if (s->cursor>n/2) {
            s->cursor=0; s->stage=INVERSE_FFT; s->half=1; s->stride=MAX_N/2;
        }
    } else if (s->stage==INSTALL) {
        float blend=1.f/(4u-s->sweep);
        for (unsigned i=j;i<j+INSTALL_WORK;++i)
            s->kernel[i]+=blend*(s->fft[i].re*s->invN-s->kernel[i]);
        s->cursor+=INSTALL_WORK;
        if (s->cursor==HEAD) {
            s->cursor=0;
            if (++s->sweep==4) {
                s->fir.partition=2;
                s->stage=PART_COPY;
            }
        }
    } else if (s->stage==PART_COPY) {
        unsigned base=s->fir.partition*PART;
        for (unsigned i=j;i<j+COPY_WORK;++i)
            s->fir.building[i]=(Complex){i<PART && base<n ? s->fft[base+i].re*s->invN : 0.f,0.f};
        s->cursor+=COPY_WORK;
        if (s->cursor==HEAD) { s->cursor=0; s->half=PART; s->stage=PART_FFT; }
    } else if (s->stage==PART_FFT) {
        smallStage(s->fir.building,s->fir.root,s->half,0,j,FFT_WORK);
        s->cursor+=FFT_WORK;
        if (s->cursor==PART) {
            s->cursor=0; s->half/=2;
            if (!s->half) s->stage=PART_SAVE;
        }
    } else {
        unsigned q=s->fir.partition;
        for (unsigned k=j;k<j+COPY_WORK && k<UNIQUE;++k)
            s->fir.filter[q][k]=s->fir.building[reversed(k,10)];
        s->cursor+=COPY_WORK;
        if (s->cursor>=UNIQUE) {
            s->cursor=0;
            if (s->fir.active<q+1) s->fir.active=q+1;
            if (++s->fir.partition>=s->fir.active && s->fir.partition>=n/PART) {
                s->fir.active=n/PART;
                s->stage=START;
            } else s->stage=PART_COPY;
        }
    }
}

INLINE float convolve(const float *history,const float *taps,unsigned n) {
    float a=0,b=0,c=0,d=0;
    for (unsigned j=0;j<n;j+=4) {
        a+=history[j]*taps[j]; b+=history[j+1]*taps[j+1];
        c+=history[j+2]*taps[j+2]; d+=history[j+3]*taps[j+3];
    }
    return (a+b)+(c+d);
}
#include "bandgate.h"
typedef struct {
    Spectrum fft;
    Bandgate gate;
    LlfxLevels levels;
    unsigned engine, rewind;
    float inverseMix;
} Zerfall;

INLINE void spectralProcess(Zerfall *module,const uint8_t *p,int32_t *stereo,unsigned frames) {
    Spectrum *s=&module->fft;
    if (!s->initialized) {
        s->initialized=1;
        module->inverseMix=p[P_MODE]==INVERSE;
        // Initial causal mask H(z)=1-d*(.60+.12 z^-1). It responds on
        // the first frame while the first input-driven mask is being built.
        s->kernel[0]=1.f-.006f*p[P_DECAY]; s->kernel[1]=-.0012f*p[P_DECAY];
    }
    for (unsigned i=0;i<frames;++i) {
        int32_t *f=stereo+2*i;
        float x=llfx_mono(f)*(1.f/8388608.f);
        s->pos=(s->pos-1)&(MAX_N-1);
        s->history[s->pos]=s->history[s->pos+MAX_N]=x;
        float wet;
        if (module->rewind) {
            // Invalidate pre-BANDGATE audio over 64 frames, retaining newly
            // arrived samples. The causal two-tap startup mask stays audible.
            unsigned at=(64-module->rewind)*16;
            for (unsigned j=at;j<at+16;++j) {
                if (j<s->pos) s->history[j]=s->history[j+MAX_N]=0;
                if (j>1 && j<HEAD) s->kernel[j]=0;
                if (j<PART) s->fir.late[0][j]=s->fir.late[1][j]=0;
            }
            float previous=module->rewind==64 ? 0.f : s->history[s->pos+1];
            wet=s->kernel[0]*x+s->kernel[1]*previous;
            --module->rewind;
        } else {
            advance(s,p);
            wet=convolve(s->history+s->pos,s->kernel,HEAD);
            if (s->fir.rootCount==PART) wet+=lateSample(&s->fir,s->history+s->pos);
        }
        float inverse=p[P_MODE]==INVERSE;
        if (module->inverseMix!=inverse)
            module->inverseMix+=inverse ? 1.f/64 : -1.f/64;
        if (module->inverseMix==1.f) wet=x-wet;
        else if (module->inverseMix>0.f) wet+=module->inverseMix*(x-2.f*wet);
        llfx_levels_tick(&module->levels);
        int32_t out=llfx_level_clip(8388608.f*(module->levels.dry*x+module->levels.wet*wet));
        f[0]=f[1]=out; ++s->clock;
    }
}

void llfx_process(void *state,const uint8_t *p,int32_t *stereo,unsigned frames) {
    Zerfall *s=state;
    llfx_levels_set(&s->levels,p[P_DRY] ? 3u*p[P_DRY]-2u : 0u,p[P_WET] ? 3u*p[P_WET]-2u : 0u);
    if (p[P_MODE]==BANDGATE) {
        if (s->engine!=2) s->gate.count=0;
        s->engine=2;
        bandProcess(&s->gate,&s->levels,p,stereo,frames);
    } else {
        if (s->engine==2 && s->fft.initialized) {
            s->rewind=64;
            s->fft.fir.phase=s->fft.fir.valid=s->fft.fir.active=0;
            s->fft.pos=s->fft.initialized=s->fft.n=s->fft.stage=s->fft.last=s->fft.clock=0;
        }
        s->engine=1;
        spectralProcess(s,p,stereo,frames);
    }
}
