// SPDX-License-Identifier: GPL-3.0-or-later
#include "../dsp.h"
#include "attack.h"

enum { STATIC, ALTERNATE, SEQUENCE, RANDOM };
enum { FORWARD, REVERSE, PENDULUM, SHUFFLE };
enum { WINDOW = 1000, RING = 1024, MASK = RING-1 };

typedef struct {
    float value, target, step;
    unsigned left;
} Ramp;

typedef struct {
    float delay[RING][2], feedback[2], last_wet[2], phase, remaining, period;
    unsigned write, valid, position, descending, mode, started;
    uint32_t rng;
    unsigned speed_key;
    float free_period, ratio, pitch;
    Ramp interval, gliss, gate;
    float fast, slow;
    unsigned cooldown;
    uint8_t armed, attack_on;
    uint8_t presses, retrig, cancel;
} Machine;
_Static_assert(sizeof(Machine)<=8448, "state budget");

INLINE void ramp_to(Ramp *r,float target,unsigned samples)
{
    if (r->target==target && (samples || !r->left)) return;
    r->target=target;
    r->left=samples;
    if (samples) r->step=(target-r->value)/samples;
    else r->value=target;
}

INLINE float tick(Ramp *r)
{
    if (r->left) {
        if (--r->left) r->value+=r->step;
        else r->value=r->target;
    }
    return r->value;
}

INLINE unsigned draw(Machine *s,unsigned count)
{
    s->rng=1664525u*s->rng+1013904223u;
    return ((s->rng>>16)*count)>>16;
}

INLINE void advance(Machine *s,unsigned mode,unsigned dir,unsigned steps,int restart)
{
    if (restart) {
        s->position=mode==SEQUENCE && dir==REVERSE ? steps-1 : 0;
        s->descending=0;
        s->remaining=s->period;
    } else if (mode==ALTERNATE) s->position^=1;
    else if (mode==SEQUENCE) {
        if (dir==SHUFFLE) s->position=draw(s,steps);
        else if (dir==REVERSE) s->position=s->position ? s->position-1 : steps-1;
        else if (dir==PENDULUM) {
            if (s->position+1>=steps) s->descending=1;
            if (!s->position) s->descending=0;
            s->position+=s->descending ? -1 : 1;
        } else if (++s->position>=steps) s->position=0;
    }
    if (mode==RANDOM) s->position=draw(s,65536);
}

INLINE float read_delay(const Machine *s,unsigned channel,float delay)
{
    unsigned n=(unsigned)delay;
    float a=n<s->valid ? s->delay[(s->write-n)&MASK][channel] : 0.f;
    float b=n+1<s->valid ? s->delay[(s->write-n-1)&MASK][channel] : 0.f;
    return a+(delay-n)*(b-a);
}

void llfx_process(void *state,const uint8_t *p,int32_t *audio,unsigned frames)
{
    Machine *s=state;
    const uint8_t *v=p+LLFX_SEQUENCE_VALUES;
    const int8_t (*patterns)[16];
    __builtin_memcpy(&patterns,p+LLFX_SEQUENCE_PATTERNS,sizeof patterns);
    unsigned mode=llfx_bits(v,0,2), rate=llfx_bits(v,14,7);
    int a=(int)llfx_bits(v,2,6)-24, b=(int)llfx_bits(v,8,6)-24;
    unsigned momentary=llfx_bits(v,28,2), glide=48*llfx_bits(v,31,9);
    float feedback=.0095f*llfx_bits(v,40,7);
    float dry=.01f*llfx_bits(v,47,7), wet=.01f*llfx_bits(v,54,7);
    unsigned pattern=llfx_bits(v,61,3), dir=llfx_bits(v,64,2), steps=llfx_bits(v,66,5);
    unsigned presses=llfx_foot_presses(p,LLFX_FOOT_UP), held=llfx_foot_held(p,LLFX_FOOT_UP);
    unsigned cancel=p[LLFX_HOLD_CANCEL], retrig=p[LLFX_RETRIG_SEQ];
    unsigned retrig_mode=llfx_bits(v,26,2);
    int attack_on=mode!=STATIC && retrig_mode==1;
    if (attack_on && !s->attack_on) {
        s->armed=1;
        s->fast=s->slow=0;
        s->cooldown=0;
    }
    s->attack_on=attack_on;
    int first=!s->started;
    // The host may deliver a press between admission and the first audio block.
    int pressed=presses!=s->presses && cancel==s->cancel && (uint8_t)(presses-s->presses)<128;
    int restart=first || s->mode!=mode || (pressed && llfx_bits(v,30,1));
    unsigned event=retrig_mode && retrig!=s->retrig ? llfx_retrig_offset(p,frames) : frames;
    s->started=1; s->mode=mode; s->presses=presses; s->cancel=cancel; s->retrig=retrig;
    if (s->speed_key!=rate+1) {
        s->free_period=192000.f*exp2_control((rate ? rate-1 : 0)*(-6.f/99.f));
        s->speed_key=rate+1;
    }
    float period=rate ? s->free_period : llfx_sync_frames(p,s->free_period);
    if (period!=s->period) {
        if (s->period) s->remaining*=period/s->period;
        s->period=period;
    }
    if (s->position>=steps && mode==SEQUENCE) s->position=steps-1;
    unsigned gliss_time=48*llfx_bits(v,77,13);
    int gliss_pitch=(int)llfx_bits(v,71,6)-24;
    ramp_to(&s->gliss,momentary==2 && held ? gliss_pitch : 0,gliss_time);
    int enabled=momentary!=1 || held;
    if (!enabled && s->gate.target) {
        s->valid=0;
        s->feedback[0]=s->feedback[1]=0;
    }
    ramp_to(&s->gate,enabled,first ? 0 : 64);
    for (unsigned i=0;i<frames;++i) {
        int attack=attack_on && llfx_attack(audio+2*i,&s->fast,&s->slow,&s->cooldown,&s->armed);
        if (attack) {
            s->armed=0;
            s->cooldown=LLFX_ATTACK_COOLDOWN;
        }
        if ((i==0 && restart) || i==event || attack) advance(s,mode,dir,steps,1);
        else if (mode!=STATIC && s->remaining<=0.f) {
            s->remaining+=period;
            advance(s,mode,dir,steps,0);
        }
        if (mode!=STATIC) s->remaining-=1.f;
        int target=a;
        if (mode==ALTERNATE && s->position) target=b;
        else if (mode==SEQUENCE) target=pattern<4 ? patterns[pattern][s->position] :
            (int)llfx_bits(v,90+6*s->position,6)-24;
        else if (mode==RANDOM) {
            int lo=a<b ? a : b, hi=a<b ? b : a;
            target=lo+(int)((s->position*(unsigned)(hi-lo+1))>>16);
        }
        ramp_to(&s->interval,target,first && !i ? 0 : glide);
        float pitch=tick(&s->interval)+tick(&s->gliss);
        float gate=tick(&s->gate);
        if (!enabled) {
            // Fade from the last wet sample. The history is already invalid,
            // even if another press arrives before the 64-frame fade finishes.
            if (gate) for (unsigned ch=0;ch<2;++ch) {
                int32_t *out=audio+2*i+ch;
                *out=pcm24(*out+gate*(s->last_wet[ch]-*out));
            }
            continue;
        }
        if (s->pitch!=pitch || !s->ratio) {
            s->ratio=exp2_control(pitch*(1.f/12.f));
            s->pitch=pitch;
        }
        s->phase=wrap1(s->phase+(1.f-s->ratio)*(1.f/WINDOW));
        float other=wrap1(s->phase+.5f);
        float weight=1.f-__builtin_fabsf(2.f*s->phase-1.f);
        if (s->valid<RING) ++s->valid;
        for (unsigned ch=0;ch<2;++ch) {
            int32_t *out=audio+2*i+ch;
            float input=*out;
            float x=pcm24(input+feedback*s->feedback[ch]);
            s->delay[s->write][ch]=x;
            float y=x;
            if (pitch!=0.f) {
                float head=read_delay(s,ch,s->phase*WINDOW);
                float tail=read_delay(s,ch,other*WINDOW);
                y=tail+weight*(head-tail);
            }
            s->feedback[ch]=y;
            s->last_wet[ch]=dry*input+wet*y;
            *out=pcm24(input+gate*(s->last_wet[ch]-input));
        }
        s->write=(s->write+1)&MASK;
    }
}
