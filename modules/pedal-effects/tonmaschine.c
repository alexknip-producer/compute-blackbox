// SPDX-License-Identifier: GPL-3.0-only
// Adapted from isod89/pocket-synth, sy_engine.c poly() and sy_init(),
// upstream e5934968ec6c397958a5b099883f250e8934672f (Pocket Synth contributors).
// Streaming 48/24 kHz LLFX port, no pitch tracking, no block-size dependency.
#include "llfx.h"
#include "levels.h"

#define NB 24
typedef struct { float b0,a1,a2; } Coeff;
typedef struct { float z1,z2,env,inv,prev,ff; } Band;
// Constant-peak band-pass, Q=7, 80*2^(band/6) Hz at 24 kHz.
static const Coeff bank[NB] = {
    {0.001493652799f, -1.996574717f, 0.9970126944f},
    {0.001676230165f, -1.996095828f, 0.9966475397f},
    {0.001881073645f, -1.995542891f, 0.9962378527f},
    {0.002110883955f, -1.994902850f, 0.9957782321f},
    {0.002368684976f, -1.994160023f, 0.9952626300f},
    {0.002657861036f, -1.993295516f, 0.9946842779f},
    {0.002982198017f, -1.992286496f, 0.9940356040f},
    {0.003345928534f, -1.991105293f, 0.9933081429f},
    {0.003753781329f, -1.989718288f, 0.9924924373f},
    {0.004211034962f, -1.988084536f, 0.9915779301f},
    {0.004723575727f, -1.986154048f, 0.9905528485f},
    {0.005297959467f, -1.983865669f, 0.9894040811f},
    {0.005941476670f, -1.981144440f, 0.9881170467f},
    {0.006662219703f, -1.977898331f, 0.9866755606f},
    {0.007469150388f, -1.974014183f, 0.9850616992f},
    {0.008372165114f, -1.969352691f, 0.9832556698f},
    {0.009382153332f, -1.963742200f, 0.9812356933f},
    {0.01051104335f, -1.956971044f, 0.9789779133f},
    {0.01177182671f, -1.948778125f, 0.9764563466f},
    {0.01317854879f, -1.938841348f, 0.9736429024f},
    {0.01474624826f, -1.926763499f, 0.9705075035f},
    {0.01649082129f, -1.912055079f, 0.9670183574f},
    {0.01842877727f, -1.894113596f, 0.9631424455f},
    {0.02057684058f, -1.872198790f, 0.9588463188f},
};
typedef struct {
    Band b[NB];
    LlfxLevels levels;
    float input_z, input_pair, wet_prev, wet_now;
    float dc_x, dc_y, tone_z, pwm_phase;
    float color, sub, up, tone;
    unsigned phase, tick, initialized;
} State;
_Static_assert(sizeof(State)==668, "manifest state size");

static inline float shape(float x) {
    if (x>1.5f) x=1.5f;
    if (x<-1.5f) x=-1.5f;
    return x-0.148148148f*x*x*x;
}

static float half_rate(State *s,float x,unsigned wave) {
    float sum=0.f;
    float ph=s->pwm_phase+0.65f/24000.f;
    if(ph>=1.f) ph-=1.f;
    s->pwm_phase=ph;
    float tri=ph<0.5f ? 4.f*ph-1.f : 3.f-4.f*ph;
    float ofs=wave==3 ? .5f*tri*s->color : wave==0 ? .6f*s->color : 0.f;
    for(unsigned j=0;j<NB;j++) {
        Band *b=&s->b[j];
        const Coeff *c=&bank[j];
        float v=c->b0*x;
        float y=v+b->z1;
        b->z1=b->z2-c->a1*y;
        b->z2=-v-c->a2*y;
        float a=y<0.f?-y:y;
        // Match upstream's attack/release at the new internal rate.
        b->env+=(a-b->env)*(a>b->env?.0369f:.003684f);
        // Stagger reciprocal updates, rather than burst all 24 on one sample.
        if(((s->tick+j)&7u)==0)
            b->inv=b->env>1.e-5f ? 1.f/(1.6f*b->env) : 0.f;
        if(y>=0.f && b->prev<0.f) b->ff=b->ff>0.f?-1.f:1.f;
        b->prev=y;
        if(b->env<1.e-5f || b->inv==0.f) continue;
        float u=y*b->inv;
        float o=wave==1 ? .7f*shape(4.f*u)+.5f*(2.f*a*b->inv-1.f)
                         : shape((wave==2?1.2f:4.f)*(u-ofs));
        if(s->sub>0.f) o+=s->sub*b->ff;
        if(s->up>0.f) o+=s->up*(2.f*a*b->inv-.9f);
        sum+=o*b->env;
    }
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
    llfx_levels_set(&s->levels,p[5],p[6]);
    if(!s->initialized) {
        s->color=color; s->sub=sub; s->up=up; s->tone=tone;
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
