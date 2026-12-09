// SPDX-License-Identifier: GPL-3.0-only
// EXT excitation of the SC-02/SSI-263A vowel tract, using STIMMASCHINE articulation.
// Original VOICE acoustic calibration (C) 2026 Leo Kuroshita, Hügelton Instruments.
#include "../dsp.h"
#include "attack.h"
#include "phones.h"

enum { RANDOM_PHONE=33, PERIOD=48, TALK_AUTO=201 };
typedef struct {
    float last, previous, feed, feed_step, radius2, damping_step;
    float target_feed, target_radius2, last_hz, last_width;
} Resonator;
typedef struct {
    Resonator pole[5];
    float hz[5], radiation;
    float phase, auto_phase, held, progress, fast, slow, gain, mix;
    uint32_t rng, lfo_rng, cooldown, grid_a, grid_b;
    unsigned tick;
    uint8_t armed, moving, a, b, selector_a, selector_b, was_auto, hold, held_valid;
    uint8_t step_phone, hard_step;
    float held_wet, degrade_peak;
} Stimm;
_Static_assert(sizeof(Stimm)==300,"module state size");

INLINE unsigned draw(uint32_t *state)
{
    *state=*state*1664525u+1013904223u;
    return *state;
}

INLINE void select_phone(uint8_t *phone,unsigned *grid,unsigned selector,uint32_t *rng)
{
    *phone=selector==RANDOM_PHONE ? ((draw(rng)>>16)*RANDOM_PHONE)>>16 : selector;
    *grid=locus(*phone);
}

INLINE float blend(float a,float b,float t) { return a+(b-a)*t; }

INLINE void tune(Resonator *p,float hz,float width,int cold)
{
    if (!cold) {
        p->feed=p->target_feed;
        p->radius2=p->target_radius2;
        if (hz==p->last_hz && width==p->last_width) {
            p->feed_step=0;
            p->damping_step=0;
            return;
        }
    }
    p->last_hz=hz; p->last_width=width;
    float r=exp2_control(width*(-3.14159265f/48000.f/0.69314718f));
    // 4*r*sin(pi*f/fs)^2 avoids subtractive cancellation at low F1.
    float x=hz*(3.14159265f/48000.f), x2=x*x;
    float sn=x*(1.f+x2*(-1.f/6.f+x2*(1.f/120.f-x2/5040.f)));
    p->target_feed=(1.f-r)*(1.f-r)+4.f*r*sn*sn;
    p->target_radius2=r*r;
    if (cold) {
        p->feed=p->target_feed;
        p->radius2=p->target_radius2;
    }
    p->feed_step=(p->target_feed-p->feed)/PERIOD;
    p->damping_step=(p->target_radius2-p->radius2)/PERIOD;
}

INLINE float resonate(Resonator *p,float x)
{
    float y=p->last+p->radius2*(p->last-p->previous)+p->feed*(x-p->last);
    p->previous=p->last;
    p->last=y;
    p->feed+=p->feed_step;
    p->radius2+=p->damping_step;
    return y;
}

INLINE float rate_hz(const uint8_t *p, unsigned rate)
{
    if (rate<18) {
        float hz=llfx_master_bpm(p)*(1u<<(rate%6))*(1.f/240.f);
        if (rate>=12) return hz*(2.f/3.f);
        if (rate>=6) return hz*1.5f;
        return hz;
    }
    float knob=(rate-18)*.01f;
    return .05f+9.95f*knob*knob;
}

INLINE void targets(Stimm *s,const uint8_t *p)
{
    float semitones=(int)p[4]-12;
    if (p[6]) {
        float hz=rate_hz(p,p[5]);
        float phase=s->phase;
        if (p[7]==2 && !s->held_valid)
            s->held=(draw(&s->lfo_rng)>>8)*(2.f/16777216.f)-1.f;
        float wave=p[7]==0 ? 1.f-4.f*__builtin_fabsf(phase-.5f) :
                   p[7]==1 ? (phase<.5f ? 1.f : -1.f) : s->held;
        semitones+=p[6]*wave;
        s->held_valid=p[7]==2 && phase+hz*.001f<1.f;
        s->phase=wrap1(phase+hz*.001f);
    }
    float scale=exp2_control(semitones/12.f);
    unsigned a=s->grid_a, b=s->grid_b;
    float t=p[2] ? s->progress : 0.f;
    s->hard_step=0;
    if (p[2]==TALK_AUTO) {
        float phase=s->auto_phase;
        float next=phase+rate_hz(p,p[12])*.001f;
        t=1.f-2.f*__builtin_fabsf(phase-.5f);
        unsigned slew=p[13];
        if (!slew) {
            t=phase>=.25f && phase<.75f ? 1.f : 0.f;
            uint8_t phone=1+(t ? s->b : s->a);
            s->hard_step=s->step_phone && phone!=s->step_phone;
            s->step_phone=phone;
        } else {
            s->step_phone=0;
            if (slew<100) {
                // Shorten the ramp around the midpoint of each half-cycle.
                t=.5f+(t-.5f)*(100.f/slew);
                t=t<0.f ? 0.f : t>1.f ? 1.f : t;
            }
        }
        // Keep the turning phoneme and draw the next destination at zero weight.
        if (next>=1.f && p[1]==RANDOM_PHONE)
            select_phone(&s->b,&s->grid_b,p[1],&s->rng);
        else if (phase<.5f && next>=.5f && p[0]==RANDOM_PHONE)
            select_phone(&s->a,&s->grid_a,p[0],&s->rng);
        s->auto_phase=wrap1(next);
    } else s->step_phone=0;
    s->hz[0]=25.f*blend(a&255,b&255,t)*scale;
    s->hz[1]=25.f*blend((a>>8)&255,(b>>8)&255,t)*scale;
    s->hz[2]=25.f*blend((a>>16)&255,(b>>16)&255,t)*scale;
    s->hz[3]=25.f*blend(a>>24,b>>24,t)*scale;
    s->hz[4]=4200.f*scale;

    if (s->moving && p[2] && p[2]!=TALK_AUTO) {
        s->progress+=.1f/p[2]; // one millisecond per tick; TALK uses 10 ms units
        if (s->progress>=1.f) { s->progress=1.f; s->moving=0; }
    }
}

INLINE void tune_section(Stimm *s,unsigned j,float width,int cold)
{
    volatile unsigned index=j;
    float base=index==0 ? 65.f : index==1 ? 150.f : index==2 ? 260.f :
               index==3 ? 720.f : index==4 ? 940.f : 480.f;
    // Keep resonant gain bounded when transposing the tract upwards.
    float scale=s->hz[4]/4200.f;
    float bw=base*width*(scale>1.f ? scale : 1.f);
    Resonator *pole=&s->pole[j];
    float hz=s->hz[j];
    // A short acoustic transition limits energy pumped into a ringing
    // tract by square edges and unrelated random loci.
    if (!cold && !(s->hard_step && j<4) && __builtin_fabsf(hz-pole->last_hz)>.1f)
        hz=blend(pole->last_hz,hz,.25f);
    tune(pole,hz,bw<45.f ? 45.f : bw,cold);
}

INLINE float degrade_sample(Stimm *s,float wet,unsigned length,float step,float inv_step,
                            float gate,float gate_slope,float gain)
{
    float magnitude=__builtin_fabsf(wet);
    float released=s->degrade_peak*.975f;
    s->degrade_peak=magnitude>released ? magnitude : released;
    if (s->degrade_peak<gate) {
        s->held_wet=0.f;
        s->hold=0;
        return 0.f;
    }
    if (!s->hold || s->hold>length) {
        // Round towards zero on either side. The first step on both
        // polarities stays silent, and quantization cannot add amplitude.
        float quantized=(unsigned)(magnitude*inv_step)*step;
        s->held_wet=(wet<0.f ? -quantized : quantized)*gain;
        s->hold=length;
    }
    --s->hold;
    float knee=(s->degrade_peak-gate)*gate_slope;
    return s->held_wet*(knee<1.f ? knee : 1.f);
}

void llfx_process(void *state,const uint8_t *p,int32_t *pcm,unsigned frames)
{
    Stimm *s=state;
    int cold=!s->rng && !s->lfo_rng;
    if (cold) {
        s->rng=0x632be5abu^llfx_clock_word(p,LLFX_AUDIO_FRAME);
        s->lfo_rng=0xa511e9b3u;
        s->armed=1;
    }
    int automatic=p[2]==TALK_AUTO;
    int entering_auto=automatic && !s->was_auto;
    if (entering_auto) s->auto_phase=0.f;
    if (cold || p[0]!=s->selector_a || (entering_auto && p[0]==RANDOM_PHONE))
        select_phone(&s->a,&s->grid_a,p[0],&s->rng);
    if (cold || p[1]!=s->selector_b || (entering_auto && p[1]==RANDOM_PHONE))
        select_phone(&s->b,&s->grid_b,p[1],&s->rng);
    s->selector_a=p[0]; s->selector_b=p[1];
    s->was_auto=automatic;
    if (!p[2] || automatic) { s->progress=0; s->moving=0; }
    float sens=(100-p[3])*.02f;
    float threshold=64.f+2200.f*sens*sens*sens;
    unsigned degrade=p[10];
    unsigned hold_length=1+degrade*degrade/300;
    float step=degrade ? exp2_control(degrade*.16f) : 1.f;
    float inv_step=1.f/step;
    float depth2=degrade*degrade*.0001f;
    float gate=1.f+160000.f*depth2*depth2;
    float gate_slope=2.f/gate;
    float compensation=1.f-.28f*depth2;
    if (!degrade) {
        s->hold=0;
        s->held_wet=s->degrade_peak=0.f;
    }
    const int32_t *peaks=llfx_input_peak(p);
    for (unsigned i=0;i<frames;++i,pcm+=2) {
        if (!automatic && (p[2] || p[0]==RANDOM_PHONE)) {
            int32_t side[2]={peaks ? peaks[i] : 0,peaks ? peaks[i] : 0};
            if (llfx_attack_threshold(side,&s->fast,&s->slow,&s->cooldown,&s->armed,threshold)) {
                s->armed=0; s->cooldown=LLFX_ATTACK_COOLDOWN;
                if (p[0]==RANDOM_PHONE) select_phone(&s->a,&s->grid_a,p[0],&s->rng);
                if (p[2] && p[1]==RANDOM_PHONE) select_phone(&s->b,&s->grid_b,p[1],&s->rng);
                s->progress=0; s->moving=p[2]!=0;
            }
        }
        if (!s->tick) {
            targets(s,p);
            s->gain=1.995262315f*exp2_control(((int)p[11]-24)*.166096405f); // +6 dB after Mix
            s->mix=p[9]*.01f;
        }
        // Distribute pole setup over six DMA8 jobs. Each section's ramp
        // spans exactly 48 samples regardless of the host block length.
        if (!(s->tick&7) && s->tick<40) {
            float bandwidth=exp2_control((50-(int)p[8])*.024f);
            if (cold) {
                for (unsigned j=0;j<5;++j) tune_section(s,j,bandwidth,1);
            } else tune_section(s,s->tick>>3,bandwidth,0);
        }
        float x=llfx_mono(pcm);


        for (unsigned j=0;j<5;++j) x=resonate(&s->pole[j],x);
        float wet=.19f*x+.36f*(x-s->radiation);
        s->radiation=x;
        if (degrade)
            wet=degrade_sample(s,wet,hold_length,step,inv_step,gate,gate_slope,compensation);
        pcm[0]=pcm24(s->gain*blend(pcm[0],wet,s->mix));
        pcm[1]=pcm24(s->gain*blend(pcm[1],wet,s->mix));
        if (++s->tick==PERIOD) s->tick=0;
        cold=0;
    }
}
