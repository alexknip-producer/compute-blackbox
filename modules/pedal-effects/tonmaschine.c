// SPDX-License-Identifier: GPL-3.0-only
// Adapted from isod89/pocket-synth, sy_engine.c poly() and sy_init(),
// upstream e5934968ec6c397958a5b099883f250e8934672f (Pocket Synth contributors).
// Streaming 48/24 kHz LLFX port, no pitch tracking, no block-size dependency.
#include "llfx.h"
#include "levels.h"

#define NB 24
typedef struct { float b0,a1,a2; } Coeff;
typedef struct { float z1,z2,env,inv,prev,ff,lift; } Band;
typedef struct { float gain,shift_gain; unsigned age,rank; } Articulation;
// Constant-peak band-pass, adjustable Q (default 7), 80*2^(band/6) Hz at 24 kHz.
typedef struct {
    Band b[NB];
    Coeff bank[NB];
    LlfxLevels levels;
    float input_z, input_pair, wet_prev, wet_now;
    float dc_x, dc_y, tone_z, pwm_phase;
    float color, sub, up, tone, flatten, band_peak;
    unsigned phase, tick, initialized;
    Articulation art[NB];
    float attack_inv,sweep_mix;
    unsigned attack_ticks,spread_ticks,order,random,shift_relax;
    int shift;
    float q_factor,q_target,q_w;
    unsigned q_code,q_index,q_pass;
} State;
_Static_assert(sizeof(State)==1500, "manifest state size");

static inline __attribute__((always_inline)) float shape(float x) {
    if (x>1.5f) x=1.5f;
    if (x<-1.5f) x=-1.5f;
    return x-0.148148148f*x*x*x;
}

// All band articulation work shares the existing staggered 3 kHz
// control ticks (three bands per 24 kHz sample).
static inline __attribute__((always_inline)) void attack_tick(State *s,Band *b,Articulation *a,unsigned j) {
    if(a->age && (b->env<.00008f || b->env<.005f*s->band_peak)) {
        a->age=0; a->gain=0.f;
    }
    if(!a->age) {
        if(b->env<.00015f || b->env<.01f*s->band_peak) return;
        a->age=1;
        unsigned r=s->random;
        r^=r<<13; r^=r>>17; r^=r<<5;
        s->random=r;
        a->rank=r>>24;
    }
    unsigned rank=(j*256u+11u)/23u;
    if(s->order==1) rank=256u-rank;
    else if(s->order==2) rank=a->rank;
    else if(s->order>=3) {
        unsigned dist=j<12?22u-2u*j:2u*j-24u;
        rank=(dist*256u+11u)/22u;
        if(s->order==4) rank=256u-rank;
    }
    unsigned delay=(s->spread_ticks*rank+128u)>>8;
    unsigned elapsed=a->age-1;
    float target=elapsed>delay?(elapsed-delay)*s->attack_inv:0.f;
    if(target>1.f) target=1.f;
    a->gain=target;
    if(a->age<12001u) a->age++;
}

// Move only the analysis envelope, never the carrier frequency. With
// two semitones per band, odd shifts interpolate adjacent envelopes.
// Reuse the destination's normalization reciprocal; no new division.
static inline __attribute__((always_inline)) float shift_target(State *s,Band *b,unsigned j) {
    if(!s->shift) return 1.f;
    int pos=2*(int)j-s->shift;
    float env=0.f;
    if(pos>=0 && pos<=46) {
        unsigned k=(unsigned)pos>>1;
        env=s->b[k].env;
        if(pos&1) env=.5f*(env+s->b[k+1].env);
    } else if(pos==-1) env=.5f*s->b[0].env;
    else if(pos==47) env=.5f*s->b[NB-1].env;
    // The input itself supplies the carriers; do not amplify silence
    // or a vanishing filter skirt to synthesize a missing carrier.
    if(b->env<.0001f || b->env<.005f*s->band_peak || b->inv==0.f) return 0.f;
    float ratio=1.6f*b->inv*env;
    return ratio>8.f?8.f:ratio;
}

// Same constant-peak RBJ filter as v4. Factor is 1/(2Q).
static inline __attribute__((always_inline)) void band_coeff(Coeff *c,float w,float factor) {
    float w2=w*w;
    float sn=w*(1.f+w2*(-1.f/6.f+w2*(1.f/120.f-w2/5040.f)));
    float cs=1.f+w2*(-.5f+w2*(1.f/24.f-w2/720.f));
    float alpha=sn*factor;
    float inv=1.f/(1.f+alpha);
    c->b0=alpha*inv;
    c->a1=-2.f*cs*inv;
    c->a2=(1.f-alpha)*inv;
}

// No work at a settled Q apart from a single condition per half-rate
// sample. During movement update one band every 8 samples; four sweeps
// interpolate the bandwidth over 32 ms, without a block of 24 divisions.
static inline __attribute__((always_inline)) void q_tick(State *s) {
    if(!s->q_pass || (s->tick&7u)) return;
    if(!s->q_index) {
        s->q_factor=s->q_pass==1u?s->q_target:
            s->q_factor+(s->q_target-s->q_factor)*(1.f/s->q_pass);
        s->q_w=0.0209439510239f;
    }
    band_coeff(&s->bank[s->q_index],s->q_w,s->q_factor);
    s->q_w*=1.12246204830937f;
    if(++s->q_index==NB) {
        s->q_index=0;
        s->q_pass--;
    }
}

static inline __attribute__((always_inline)) float half_rate(State *s,float x,unsigned wave) {
    q_tick(s);
    float sum=0.f, peak=0.f;
    const float flatten=s->flatten;
    unsigned sweep_on=s->attack_ticks||s->spread_ticks;
    if(sweep_on) s->sweep_mix+=.02f*(1.f-s->sweep_mix);
    else if(s->sweep_mix>0.f) {
        s->sweep_mix*=.98f;
        if(s->sweep_mix<1.e-5f) {
            s->sweep_mix=0.f;
            for(unsigned j=0;j<NB;j++) { s->art[j].age=0; s->art[j].gain=0.f; }
        }
    }
    const float sweep=s->sweep_mix;
    unsigned shifted=s->shift||s->shift_relax;
    if(s->shift) s->shift_relax=1600;
    else if(s->shift_relax) s->shift_relax--;
    float ph=s->pwm_phase+0.65f/24000.f;
    if(ph>=1.f) ph-=1.f;
    s->pwm_phase=ph;
    float tri=ph<0.5f ? 4.f*ph-1.f : 3.f-4.f*ph;
    float ofs=wave==3 ? .5f*tri*s->color : wave==0 ? .6f*s->color : 0.f;
    for(unsigned j=0;j<NB;j++) {
        Band *b=&s->b[j];
        const Coeff *c=&s->bank[j];
        Articulation *art=&s->art[j];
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
            if(sweep_on) attack_tick(s,b,art,j);
            if(shifted) art->shift_gain+=.12f*(shift_target(s,b,j)-art->shift_gain);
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
        if(sweep>0.f) amplitude*=1.f+sweep*(art->gain-1.f);
        if(shifted) amplitude*=art->shift_gain;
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
    unsigned attack=3u*(p[8]+((unsigned)p[9]<<8));
    unsigned spread=3u*(p[10]+((unsigned)p[11]<<8));
    if(attack>6000u) attack=6000u;
    if(spread>6000u) spread=6000u;
    s->spread_ticks=spread; s->order=p[12];
    s->shift=(int)p[13]-12;
    if(s->shift<-12) s->shift=-12;
    if(s->shift>12) s->shift=12;
    if(!s->initialized || s->attack_ticks!=attack) {
        s->attack_ticks=attack;
        s->attack_inv=1.f/(attack<6u?6u:attack);
    }
    unsigned q=p[14];
    if(q<4u) q=4u;
    if(q>40u) q=40u;
    if(!s->initialized || s->q_code!=q) {
        s->q_code=q;
        s->q_target=q==14u?1.f/14.f:1.f/q;
        if(!s->initialized) s->q_factor=s->q_target;
        else s->q_pass=4u;
    }
    llfx_levels_set(&s->levels,p[5],p[6]);
    if(!s->initialized) {
        s->color=color; s->sub=sub; s->up=up; s->tone=tone; s->flatten=flatten;
        s->sweep_mix=(attack||spread)?1.f:0.f;
        s->random=0x9e3779b9u;
        for(unsigned j=0;j<NB;j++) s->art[j].shift_gain=1.f;
        // No static data/relocations in native LLFX. Calculate the same RBJ
        // coefficients once. All w are below 0.30 radians, so the Taylor
        // approximations are accurate to float precision in this range.
        float w=0.0209439510239f;
        for(unsigned j=0;j<NB;j++) {
            band_coeff(&s->bank[j],w,s->q_factor);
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
