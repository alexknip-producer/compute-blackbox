// SPDX-License-Identifier: GPL-3.0-only
// Adapted from isod89/pocket-synth, sy_engine.c poly() and sy_init(),
// upstream e5934968ec6c397958a5b099883f250e8934672f (Pocket Synth contributors).
// Streaming 48/24 kHz LLFX port, no pitch tracking, no block-size dependency.
#include "llfx.h"
#include "levels.h"

#define NB 24
typedef struct { float b0,a1,a2; } Coeff;
typedef struct { float z1,z2,env,inv,prev,ff,lift; } Band;
// Constant-peak band-pass, Q=7, 80*2^(band/6) Hz at 24 kHz.
typedef struct {
    Band b[NB];
    Coeff bank[NB];
    LlfxLevels levels;
    float input_z, input_pair, wet_prev, wet_now;
    float dc_x, dc_y, tone_z, pwm_phase;
    float color, sub, up, tone, flatten, band_peak;
    unsigned phase, tick, initialized;
} State;
_Static_assert(sizeof(State)==1060, "manifest state size");

static inline __attribute__((always_inline)) float shape(float x) {
    if (x>1.5f) x=1.5f;
    if (x<-1.5f) x=-1.5f;
    return x-0.148148148f*x*x*x;
}

static inline __attribute__((always_inline)) float half_rate(State *s,float x,unsigned wave) {
    float sum=0.f, peak=0.f;
    const float flatten=s->flatten;
    float ph=s->pwm_phase+0.65f/24000.f;
    if(ph>=1.f) ph-=1.f;
    s->pwm_phase=ph;
    float tri=ph<0.5f ? 4.f*ph-1.f : 3.f-4.f*ph;
    float ofs=wave==3 ? .5f*tri*s->color : wave==0 ? .6f*s->color : 0.f;
    for(unsigned j=0;j<NB;j++) {
        Band *b=&s->b[j];
        const Coeff *c=&s->bank[j];
        float v=c->b0*x;
        float y=v+b->z1;
        b->z1=b->z2-c->a1*y;
        b->z2=-v-c->a2*y;
        float a=y<0.f?-y:y;
        // Match upstream's attack/release at the new internal rate.
        b->env+=(a-b->env)*(a>b->env?.0369f:.003684f);
        // Stagger reciprocal updates, rather than burst all 24 on one sample.
        if(b->env>peak) peak=b->env;
        if(((s->tick+j)&7u)==0) {
            b->inv=b->env>1.e-5f ? 1.f/(1.6f*b->env) : 0.f;
            if(flatten>0.f && b->env>0.0001f && b->inv>0.f) {
                // Pull active partials towards the loudest band's envelope,
                // using the reciprocal already computed for the waveshaper.
                // Full lift at ratios <=4; taper to zero by ratio 12 to
                // avoid bringing up distant filter skirts and weak noise.
                float ratio=1.6f*b->inv*s->band_peak;
                float target=ratio-1.f;
                if(target<0.f) target=0.f;
                if(target>3.f) target=3.f;
                if(ratio>4.f) {
                    float knee=(12.f-ratio)*.125f;
                    target*=knee>0.f?knee:0.f;
                }
                // Absolute noise knee: never boost below -80 dBFS envelope;
                // fade in to full eligibility by approximately -68 dBFS.
                float gate=(b->env-.0001f)*3333.3333f;
                if(gate<1.f) target*=gate;
                b->lift+=.12f*(target-b->lift);
            } else {
                b->lift+=.12f*(0.f-b->lift);
            }
        }
        if(y>=0.f && b->prev<0.f) b->ff=b->ff>0.f?-1.f:1.f;
        b->prev=y;
        if(b->env<1.e-5f || b->inv==0.f) continue;
        float u=y*b->inv;
        float o=wave==1 ? .7f*shape(4.f*u)+.5f*(2.f*a*b->inv-1.f)
                         : shape((wave==2?1.2f:4.f)*(u-ofs));
        if(s->sub>0.f) o+=s->sub*b->ff;
        if(s->up>0.f) o+=s->up*(2.f*a*b->inv-.9f);
        float amplitude=b->env;
        if(flatten>0.f) amplitude*=1.f+flatten*b->lift;
        sum+=o*amplitude;
    }
    s->band_peak=peak;
    s->tick++;
    // Original POLY normalization. The output DC blocker and tone filter
    // are streaming; DRY and WET are independent, with SDK gain ramps.
    return 8.f*sum;
}
void llfx_process(void *state,const uint8_t *p,int32_t *pcm,unsigned frames) {
    State *s=state;
    unsigned wave=p[0];
    const float color=p[1]*.01f, sub=p[2]*.01f, up=p[3]*.01f;
    const float tone=.065f+.535f*p[4]*.01f;
    const float flatten=p[7]*.01f;
    llfx_levels_set(&s->levels,p[5],p[6]);
    if(!s->initialized) {
        s->color=color; s->sub=sub; s->up=up; s->tone=tone; s->flatten=flatten;
        // No static data/relocations in native LLFX. Calculate the same RBJ
        // coefficients once. All w are below 0.30 radians, so the Taylor
        // approximations are accurate to float precision in this range.
        float w=0.0209439510239f;
        for(unsigned j=0;j<NB;j++) {
            float w2=w*w;
            float sn=w*(1.f+w2*(-1.f/6.f+w2*(1.f/120.f-w2/5040.f)));
            float cs=1.f+w2*(-.5f+w2*(1.f/24.f-w2/720.f));
            float alpha=sn*(1.f/14.f);
            float inv=1.f/(1.f+alpha);
            s->bank[j].b0=alpha*inv;
            s->bank[j].a1=-2.f*cs*inv;
            s->bank[j].a2=(1.f-alpha)*inv;
            w*=1.12246204830937f;
        }
        s->initialized=1;
    }
    for(unsigned i=0;i<frames;i++,pcm+=2) {
        const float input=(float)llfx_mono(pcm)*(1.f/8388608.f);
        // Causal 2-sample boxcar decimator; pair phase survives callbacks.
        float wet=s->wet_now;
        if(s->phase) {
            s->color+=.008f*(color-s->color);
            s->sub+=.008f*(sub-s->sub);
            s->up+=.008f*(up-s->up);
            s->tone+=.008f*(tone-s->tone);
            s->flatten+=.008f*(flatten-s->flatten);
            if(flatten==0.f && s->flatten<1.e-5f) s->flatten=0.f;
            s->wet_prev=s->wet_now;
            s->wet_now=half_rate(s,.5f*(s->input_pair+input),wave);
            wet=.5f*(s->wet_prev+s->wet_now);
        } else s->input_pair=input;
        s->phase^=1u;
        // DC removal after asymmetric shaping, 48 kHz, and wet tone LPF.
        float dc=wet-s->dc_x+.998f*s->dc_y;
        s->dc_x=wet; s->dc_y=dc;
        s->tone_z+=s->tone*(dc-s->tone_z);
        llfx_levels_tick(&s->levels);
        float w=s->tone_z*(8388608.f*s->levels.wet);
        pcm[0]=llfx_audio_sample(pcm[0]*s->levels.dry+w);
        pcm[1]=llfx_audio_sample(pcm[1]*s->levels.dry+w);
    }
}
