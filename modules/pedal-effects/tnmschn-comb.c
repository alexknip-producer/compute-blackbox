// SPDX-License-Identifier: GPL-3.0-only
// Adapted from isod89/pocket-synth, sy_engine.c poly() and sy_init(),
// upstream e5934968ec6c397958a5b099883f250e8934672f (Pocket Synth contributors).
// Experimental TNMSCHN COMB: 24 independent tuned feedback delays after shaping.
// Streaming 48/24 kHz LLFX port, no pitch tracking, no block-size dependency.
#include "llfx.h"
#include "levels.h"

#define NB 24
#define COMB_MEM 5248
#define COMB_MAX_AGE 604u
typedef struct {
    unsigned base, capacity, pos, delay;
    float frac, low, target;
} CombBand;
typedef struct { float b0,a1,a2; } Coeff;
typedef struct { float z1,z2,env,inv,prev,ff,lift; } Band;
typedef struct { float gain; unsigned age; } Articulation;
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
    float attack_inv,attack_mix;
    unsigned attack_ticks;
    float q_factor,q_target,q_w;
    unsigned q_code,q_index,q_pass;
    CombBand comb[NB];
    float comb_mem[COMB_MEM];
    float comb_mix,comb_feedback,comb_damp,comb_period;
    unsigned comb_age,comb_tune,comb_index,comb_remaining;
} State;
_Static_assert(sizeof(State)==22984, "manifest state size");

static inline __attribute__((always_inline)) float shape(float x) {
    if (x>1.5f) x=1.5f;
    if (x<-1.5f) x=-1.5f;
    return x-0.148148148f*x*x*x;
}

// All band articulation work shares the existing staggered 3 kHz
// control ticks (three bands per 24 kHz sample).
static inline __attribute__((always_inline)) void attack_tick(State *s,Band *b,Articulation *a) {
    if(a->age && (b->env<.00008f || b->env<.005f*s->band_peak)) {
        a->age=0; a->gain=0.f;
    }
    if(!a->age) {
        if(b->env<.00015f || b->env<.01f*s->band_peak) return;
        a->age=1;
    }
    // A band opens immediately at its onset; all use the same ramp time.
    unsigned elapsed=a->age-1;
    float target=elapsed*s->attack_inv;
    if(target>1.f) target=1.f;
    a->gain=target;
    if(a->age<6001u) a->age++;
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

// The maximum line length is two periods at -12 st. Each ring has its
// own capacity; no modulo, dynamic allocation or tables in executable RAM.
static inline __attribute__((always_inline)) float tune_ratio(unsigned tune) {
    unsigned steps=tune>12u?tune-12u:12u-tune;
    float base=tune>12u?.94387431268f:1.05946309436f, r=1.f;
    while(steps--) r*=base;
    return r;
}
static inline __attribute__((always_inline)) void comb_delay(CombBand *c,float d) {
    if(d<1.f) d=1.f;
    if(d>(float)(c->capacity-2u)) d=(float)(c->capacity-2u);
    c->delay=(unsigned)d;
    c->frac=d-(float)c->delay;
}
static inline __attribute__((always_inline)) void comb_init(State *s,unsigned tune) {
    unsigned base=0;
    float period=300.f, ratio=tune_ratio(tune);
    for(unsigned j=0;j<NB;j++) {
        CombBand *c=&s->comb[j];
        c->capacity=(unsigned)(2.f*period)+3u;
        c->base=base; base+=c->capacity;
        c->target=period*ratio;
        comb_delay(c,c->target);
        period*=.89089871814f;
    }
    s->comb_tune=tune;
}
static inline __attribute__((always_inline)) void comb_targets(State *s) {
    if(!s->comb_remaining) return;
    s->comb[s->comb_index].target=s->comb_period;
    s->comb_period*=.89089871814f;
    s->comb_index++; s->comb_remaining--;
}
static inline __attribute__((always_inline)) void comb_slew(CombBand *c) {
    float now=(float)c->delay+c->frac;
    float d=c->target-now;
    if(d==0.f) return;
    if(d<.02f && d>-.02f) now=c->target;
    else now+=.04f*d;
    comb_delay(c,now);
}
static inline __attribute__((always_inline)) float comb_sample(State *s,CombBand *c,
        float x,float feedback,float damp,float inject,float mix,unsigned age) {
    float *ring=s->comb_mem+c->base;
    float delayed=0.f;
    // The global age invalidates stale samples when the bank was disabled,
    // with no bulk memset or real-time clear. Positions need not be reset.
    if(age>=c->delay) {
        unsigned i=c->pos+c->capacity-c->delay;
        if(i>=c->capacity) i-=c->capacity;
        float a=ring[i], b=0.f;
        if(age>c->delay) b=ring[i?i-1u:c->capacity-1u];
        delayed=a+c->frac*(b-a);
    }
    if(!age) c->low=0.f;
    c->low+=damp*(delayed-c->low);
    float y=inject*x+feedback*c->low;
    // Bound a feedback loop even with graph headroom and extreme FLATTEN.
    if(y>4.f) y=4.f;
    if(y<-4.f) y=-4.f;
    ring[c->pos]=y;
    if(++c->pos==c->capacity) c->pos=0;
    return x+mix*(y-x);
}

static inline __attribute__((always_inline)) float half_rate(State *s,float x,unsigned wave) {
    q_tick(s);
    float sum=0.f, peak=0.f;
    const float mix=s->comb_mix, feedback=s->comb_feedback, damp=s->comb_damp;
    const unsigned comb_on=mix>0.f, age=s->comb_age;
    const float inject=1.f-.5f*(feedback<0.f?-feedback:feedback);
    if(comb_on) comb_targets(s);
    const float flatten=s->flatten;
    unsigned attack_on=s->attack_ticks!=0u;
    if(attack_on) s->attack_mix+=.02f*(1.f-s->attack_mix);
    else if(s->attack_mix>0.f) {
        s->attack_mix*=.98f;
        if(s->attack_mix<1.e-5f) {
            s->attack_mix=0.f;
            for(unsigned j=0;j<NB;j++) { s->art[j].age=0; s->art[j].gain=0.f; }
        }
    }
    const float attack_mix=s->attack_mix;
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
            if(attack_on) attack_tick(s,b,art);
            if(comb_on) comb_slew(&s->comb[j]);
        }
        if(y>=0.f && b->prev<0.f) b->ff=b->ff>0.f?-1.f:1.f;
        b->prev=y;
        float voice=0.f;
        if(b->env>=1.e-5f && b->inv!=0.f) {
            float u=y*b->inv;
            float o=wave==1 ? .7f*shape(4.f*u)+.5f*(2.f*a*b->inv-1.f)
                             : shape((wave==2?1.2f:4.f)*(u-ofs));
            if(s->sub>0.f) o+=s->sub*b->ff;
            if(s->up>0.f) o+=s->up*(2.f*a*b->inv-.9f);
            float amplitude=b->env;
            if(flatten>0.f) amplitude*=1.f+flatten*b->lift;
            if(attack_mix>0.f) amplitude*=1.f+attack_mix*(art->gain-1.f);
            voice=o*amplitude;
        } else if(!comb_on) continue;
        // Continue processing stored resonance even after this band goes quiet.
        if(comb_on) voice=comb_sample(s,&s->comb[j],voice,feedback,damp,inject,mix,age);
        sum+=voice;
    }
    if(comb_on && s->comb_age<COMB_MAX_AGE) s->comb_age++;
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
    if(attack>6000u) attack=6000u;
    if(!s->initialized || s->attack_ticks!=attack) {
        s->attack_ticks=attack;
        s->attack_inv=1.f/(attack<6u?6u:attack);
    }
    unsigned q=p[10];
    const float comb_mix=(p[11]>100u?100u:p[11])*.01f;
    unsigned tune=p[12]>24u?24u:p[12];
    const float comb_feedback=(p[13]>100u?100u:p[13])*(p[15]&1u?-.0098f:.0098f);
    const float comb_damp=1.f-.0092f*(p[14]>100u?100u:p[14]);
    if(s->initialized && tune!=s->comb_tune) {
        s->comb_tune=tune; s->comb_index=0; s->comb_remaining=NB;
        s->comb_period=300.f*tune_ratio(tune);
    }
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
        s->attack_mix=attack?1.f:0.f;
        s->comb_mix=comb_mix; s->comb_feedback=comb_feedback; s->comb_damp=comb_damp;
        comb_init(s,tune);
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
            if(s->comb_mix!=comb_mix) {
                s->comb_mix+=.02f*(comb_mix-s->comb_mix);
                if(comb_mix==0.f && s->comb_mix<.0001f) s->comb_mix=0.f;
            }
            if(s->comb_mix>0.f) {
                s->comb_feedback+=.02f*(comb_feedback-s->comb_feedback);
                s->comb_damp+=.02f*(comb_damp-s->comb_damp);
            } else s->comb_age=0u;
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
