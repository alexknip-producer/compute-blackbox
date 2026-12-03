// SPDX-License-Identifier: GPL-3.0-only
// Self-vocoder. The same causal band sample drives the detector and carrier.
#pragma once
enum { BG_MAX=48 };
typedef struct {
    float a1,a2,b0, y1,y2, envelope, gain;
    unsigned hold, survivor, seed;
} GateBand;
typedef struct {
    GateBand band[BG_MAX];
    float prior, older, hz;
    unsigned count, ready, cursor;
} Bandgate;

INLINE void bandSetup(Bandgate *s,unsigned index,unsigned count) {
    // Geometric centers from 55 to 16500 Hz, approximately one CBW apart.
    float spacing=count==20 ? 1.35012f : count==32 ? 1.20201f : 1.12903f;
    float w=s->hz*(TWOPI_F/48000.f);
    float alpha=.5f*w*(spacing-1.f)/eb_sqrtf(spacing);
    float inv=1.f/(1.f+alpha);
    GateBand *b=&s->band[index];
    b->a1=2.f*eb_cosf(w)*inv;
    b->a2=(alpha-1.f)*inv; b->b0=alpha*inv;
    b->y1=b->y2=b->envelope=0;
    b->gain=1; b->hold=b->survivor=0; b->seed=hash(135u+index);
    s->hz*=spacing;
}

typedef struct {
    float depth, threshold, variation, competition, attack, release, memory;
    unsigned life, subtract;
} GateControls;

INLINE void bandDecision(Bandgate *s,unsigned k,const GateControls *c) {
    GateBand *b=&s->band[k];
    // Center excluded. The first and second neighbors have different weights.
    float adjacent=0, outer=0;
    if (k) adjacent=s->band[k-1].envelope;
    if (k+1<s->ready) adjacent=maxf(adjacent,s->band[k+1].envelope);
    if (k>=2) outer=s->band[k-2].envelope;
    if (k+2<s->ready) outer=maxf(outer,s->band[k+2].envelope);
    if (!b->hold) {
        b->seed=1664525u*b->seed+1013904223u;
        // Time is in visits to this band; all bands are revisited every
        // count samples. RATE sets nominal lifetime, the seed its local spread.
        b->hold=1+((c->life*(8+(b->seed>>27)))/s->count);
    }
    --b->hold;
    float jitter=1.f+c->variation*(2.f*uniform(b->seed)-1.f)*.95f;
    float competitor=maxf(adjacent,.62f*outer);
    float threshold=(c->threshold+competitor*c->competition)*jitter;
    // The squared own-envelope law acts even on a surviving band.
    float above=unit((b->envelope-threshold)/(threshold*.45f+1.e-7f));
    float own=b->envelope/(b->envelope+.20f*threshold+1.e-12f);
    float target=threshold==0.f ? 1.f : above*above*own*own;
    if (above>.7f && !b->survivor)
        b->survivor=1+(c->life*(1+(b->seed>>29)))/s->count;
    if (b->survivor) {
        --b->survivor;
        target=maxf(target,.70f*own*own);
    }
    b->gain+=c->memory*(target-b->gain);
}
INLINE void bandProcess(Bandgate *s,LlfxLevels *levels,const uint8_t *p,int32_t *pcm,unsigned frames) {
    unsigned count=p[P_BAND_COUNT]==0 ? 20 : p[P_BAND_COUNT]==1 ? 32 : 48;
    if (count!=s->count) {
        s->count=count; s->ready=s->cursor=0;
        s->prior=s->older=0; s->hz=55;
    }
    float rate=.01f*p[P_RATE], smear=.01f*p[P_SMEAR], threshold=.01f*p[P_THRESHOLD];
    GateControls c={.depth=.01f*p[P_DECAY], .threshold=.19f*threshold*threshold*threshold,
        .variation=.01f*p[P_INSTABILITY], .competition=.00045f*p[P_COMPETITION]*p[P_COMPETITION],
        .attack=.004f+.12f*rate*rate, .release=.00055f+.012f*rate*rate,
        .memory=count/(count+5200.f*smear*smear), .life=3u+(100u-p[P_RATE])*(100u-p[P_RATE])/16u,
        .subtract=p[P_RECONSTRUCTION]};
    for (unsigned i=0;i<frames;++i) {
        // Limit cold/geometry-change work to two new sections per sample.
        if (s->ready<count) {
            bandSetup(s,s->ready,count); ++s->ready;
            bandSetup(s,s->ready,count); ++s->ready;
        }
        int32_t *f=pcm+2*i;
        float x=llfx_mono(f)*(1.f/8388608.f), drive=x-s->older;
        s->older=s->prior; s->prior=x;
        bandDecision(s,s->cursor,&c);
        if (++s->cursor>=s->ready) s->cursor=0;
        float sum=0;
        for (unsigned k=0;k<s->ready;++k) {
            GateBand *b=&s->band[k];
            float y=b->b0*drive+b->a1*b->y1+b->a2*b->y2;
            if (__builtin_fabsf(y)<1.e-18f) y=0.f;
            b->y2=b->y1; b->y1=y;
            float amplitude=__builtin_fabsf(y);
            b->envelope+=(amplitude-b->envelope)*(amplitude>b->envelope ? c.attack : c.release);
            float removed=c.depth*(1.f-b->gain);
            sum+=y*(c.subtract ? removed : 1.f-removed);
        }
        // Open gates give exactly x in subtractive reconstruction. The
        // additive route retains the phase/color of the parallel bandpasses.
        float wet=c.subtract ? x-.72f*sum : .72f*sum;
        llfx_levels_tick(levels);
        f[0]=f[1]=llfx_level_clip(8388608.f*(levels->wet*wet+levels->dry*x));
    }
}
