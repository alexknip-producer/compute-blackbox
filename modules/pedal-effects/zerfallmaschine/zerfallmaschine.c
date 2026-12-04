// SPDX-License-Identifier: GPL-3.0-only
#include "llfx.h"
#include "levels.h"
#include "multirate_delay.h"

#define INLINE static inline __attribute__((always_inline))
#include "../../ettorebox/math.h"

_Static_assert(LLFX_SAMPLE_RATE == 48000, "48 kHz mono");

enum { BANDS=20, MAX_SECTIONS=16, SLICE=8, RATES=4 };
enum { THRESHOLD, SLOPE, WIDTH, RECONSTRUCT, WET, DRY };

typedef struct { float z1, z2; } Section;
typedef struct {
    Section section[MAX_SECTIONS];
    float omega, pole, alpha;
    float a1, a2, b0, envelope, gain;
} Band;

typedef struct {
    Band band[BANDS];
    LlfxLevels levels;
    float decimator[RATES-1][64], held[RATES-1], imageLP[RATES-1];
    float omega;
    unsigned order, clock, ready;
} Bandgate;

INLINE float levelGain(float envelope,float threshold,float knee) {
    // A hard floor followed by a short squared knee. Width and slope act
    // on the carrier and detector together.
    float gain=(envelope-threshold)*knee;
    if (gain<=0.f) return 0.f;
    if (gain>=1.f) return 1.f;
    return gain*gain;
}

INLINE void prepareBand(Band *b,float target) {
    // Interpolate damping in each band before deriving the normalized
    // coefficients. The center frequency stays fixed when WIDTH moves.
    b->alpha+=.20f*(target-b->alpha);
    float inv=1.f/(1.f+b->alpha);
    b->a1=b->pole*inv;
    b->a2=(b->alpha-1.f)*inv;
    b->b0=b->alpha*inv;
}

INLINE void filterBand(Band *b,float *signal,unsigned frames,unsigned order) {
    float a1=b->a1, a2=b->a2, b0=b->b0;
    for (unsigned j=0;j<order;++j) {
        Section *s=&b->section[j];
        float z1=s->z1, z2=s->z2;
        for (unsigned i=0;i<frames;++i) {
            float driven=b0*signal[i];
            float y=driven+z1;
            z1=z2+a1*y;
            z2=a2*y-driven;
            signal[i]=y;
        }
        s->z1=z1;
        s->z2=z2;
    }
}

INLINE unsigned bandRate(unsigned band) {
    // At each reduced rate the highest center is below 0.28 Fs.
    return band<5 ? 0 : band<8 ? 1 : band<11 ? 2 : 3;
}

void llfx_process(void *state,const uint8_t *p,int32_t *stereo,unsigned frames) {
    Bandgate *s=state;
    unsigned slope=p[SLOPE]&3, order=2u<<slope;
    float width=.45f+.021f*p[WIDTH];
    // Each second-order bandpass contributes 6 dB/oct on both flanks.
    // Compensate the narrowing of the composite -3 dB band as order rises.
    float compensation=slope==0 ? 1.554f : slope==1 ? 2.299f : slope==2 ? 3.324f : 4.752f;
    float damping=.1508f*width*compensation;
    float normalization=.95f/(.65f+.65f*width);
    float threshold=.0042f*p[THRESHOLD];
    float knee=1.f/(.36f*threshold+1.e-7f);
    unsigned subtract=p[RECONSTRUCT];

    if (!s->order) s->omega=16500.f*(TWOPI_F/48000.f);
    if (s->ready && order>s->order) {
        // Clear newly enabled histories. Sections shared by both slopes
        // keep their input history.
        for (unsigned k=0;k<s->ready;++k)
            for (unsigned j=s->order;j<order;++j)
                s->band[k].section[j]=(Section){0,0};
    }
    s->order=order;
    llfx_levels_set(&s->levels,p[DRY] ? 3u*p[DRY]-2u : 0u,p[WET] ? 3u*p[WET]-2u : 0u);

    // All samples here already belong to the host's current callback.
    // Keep each filter's two states in registers over a short slice.
    while (frames) {
        unsigned count=frames<SLICE ? frames : SLICE;
        // Spread the one-time coefficient setup over the first four slices.
        if (s->ready<BANDS) {
            unsigned end=s->ready+5;
            for (;s->ready<end;++s->ready) {
                unsigned k=s->ready;
                Band *b=&s->band[k];
                b->omega=s->omega*(1u<<bandRate(k));
                b->pole=2.f*eb_cosf(b->omega);
                float target=b->omega*damping;
                b->alpha=target<.92f ? target : .92f;
                s->omega*=.74063f;
            }
        }
        float input[RATES][SLICE], sum[RATES][SLICE], carrier[SLICE];
        unsigned counts[RATES]={0,0,0,0};
        for (unsigned i=0;i<count;++i) {
            unsigned t=s->clock+i;
            float x=llfx_mono(stereo+2*i)*(1.f/8388608.f);
            input[0][counts[0]++]=x;
            for (unsigned rate=1;rate<RATES;++rate) {
                unsigned step=t>>(rate-1);
                x=mrd_decimate(s->decimator[rate-1],step,x);
                if (step&1) break;
                input[rate][counts[rate]++]=x;
            }
        }
        for (unsigned rate=0;rate<RATES;++rate)
            for (unsigned i=0;i<counts[rate];++i) sum[rate][i]=0.f;
        for (unsigned k=0;k<s->ready;++k) {
            unsigned rate=bandRate(k), samples=counts[rate];
            if (!samples) continue;
            unsigned step=1u<<rate;
            Band *b=&s->band[k];
            float target=b->omega*damping;
            prepareBand(b,target<.92f ? target : .92f);
            for (unsigned i=0;i<samples;++i) carrier[i]=input[rate][i];
            filterBand(b,carrier,samples,order);
            float envelope=b->envelope, gain=b->gain;
            for (unsigned i=0;i<samples;++i) {
                float y=carrier[i], amplitude=__builtin_fabsf(y);
                envelope+=(amplitude-envelope)*(amplitude>envelope ? .045f*step : .0028f*step);
                if (threshold==0.f) gain=1.f;
                else {
                    float targetGain=levelGain(envelope,threshold,knee);
                    gain+=(targetGain-gain)*(targetGain>gain ? .07f*step : .022f*step);
                }
                sum[rate][i]+=y*(subtract ? 1.f-gain : gain);
            }
            b->envelope=envelope;
            b->gain=gain;
        }
        unsigned read[RATES]={0,0,0,0};
        for (unsigned i=0;i<count;++i) {
            unsigned t=s->clock+i;
            float x=input[0][i], bands=sum[0][i];
            // Reconstruct from the latest available band sum. A causal pole
            // attenuates imaging without queuing a complete output sample.
            for (unsigned rate=1;rate<RATES;++rate) {
                if (!(t&((1u<<rate)-1))) s->held[rate-1]=sum[rate][read[rate]++];
                float alpha=rate==1 ? .85f : rate==2 ? .68f : .45f;
                s->imageLP[rate-1]+=alpha*(s->held[rate-1]-s->imageLP[rate-1]);
                bands+=s->imageLP[rate-1];
            }
            bands*=normalization;
            float wet=subtract ? x-bands : bands;
            llfx_levels_tick(&s->levels);
            stereo[2*i]=stereo[2*i+1]=llfx_level_clip(8388608.f*(s->levels.wet*wet+s->levels.dry*x));
        }
        s->clock+=count;
        frames-=count;
        stereo+=2*count;
    }
}
