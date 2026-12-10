// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp.h"

// Two independently accelerating, phase-continuous rotors. Wet input is
// mono (as with a physical cabinet); dry retains the original stereo image.
// All modulation trajectories are interpolated at 3 kHz, independent of DMA.
enum { SPEED, LATCH, RATE, DEPTH, WIDTH, BALANCE, MIX, DOPPLER,
       INERTIA, XOVER, XOVER_HI, MODE, LEVEL };
enum { STOP=0, SLOW=1, FAST=2, DUAL=0, FULL=1, RING=128, TICK=16 };

typedef struct {
    float phase, hz, delay[2], amp[2], dd[2], da[2];
} Rotor;

typedef struct {
    uint8_t speed, manual, bind, presses, cancel, seen;
    uint8_t reserved[LLFX_RETAINED_STATE_BYTES-6];
} RotaryControl;
_Static_assert(sizeof(RotaryControl)==LLFX_RETAINED_STATE_BYTES, "retained control prefix");

typedef struct {
    RotaryControl control;
    float ring[2][RING];
    Rotor r[2];
    float lp, crossover, rate, depth, width, doppler, balance;
    float dry, wet, dry_target, wet_target, up[2], down[2];
    float boost, boost_next, boost_step;
    uint32_t key[4];
    unsigned write, valid, tick, initialized, mode;
} Rotary;
_Static_assert(sizeof(Rotary)<=1280, "manifest state size");

INLINE unsigned cap(unsigned x,unsigned hi) { return x>hi ? hi : x; }
INLINE float pct(unsigned x) { return cap(x,100)*.01f; }
INLINE uint32_t key4(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1]<<8) |
           ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}
INLINE float min1(float x) { return x>1.f ? 1.f : x; }

INLINE float target_hz(unsigned rotor,unsigned speed,float rate)
{
    if(speed==STOP) return 0.f;
    if(rotor==0) return rate*(speed==FAST ? 6.67f : .83f);
    return rate*(speed==FAST ? 7.14f : .97f);
}

INLINE void configure(Rotary *s,const uint8_t *p,unsigned first)
{
    uint32_t a=key4(p), b=key4(p+4), c=key4(p+8), d=p[LEVEL];
    if(!first && s->key[0]==a && s->key[1]==b &&
       s->key[2]==c && s->key[3]==d) return;
    s->key[0]=a; s->key[1]=b; s->key[2]=c; s->key[3]=d;
    s->rate=.01f*cap(p[RATE]<25 ? 25 : p[RATE],200);
    s->depth=pct(p[DEPTH]);
    s->width=pct(p[WIDTH])*(1.f/6.f); // microphone separation: 0..120 degrees
    s->doppler=pct(p[DOPPLER]);
    s->balance=pct(p[BALANCE]);
    s->mode=p[MODE]&1u;
    unsigned hz=(unsigned)p[XOVER]|((unsigned)p[XOVER_HI]<<8);
    hz=cap(hz<200 ? 200 : hz,2000);
    float x=hz*(6.28318530718f/48000.f);
    // Complementary first-order crossover, exact low+high reconstruction.
    s->crossover=x*(1.f+x*(-.5f+x*(1.f/6.f-x/24.f)));
    float mix=pct(p[MIX]);
    float gain=exp2_control(((int)cap(p[LEVEL],24)-12)*.166096405f);
    s->dry_target=gain*(1.f-mix);
    s->wet_target=gain*mix;
    unsigned inertia=cap(p[INERTIA],200);
    float k=inertia ? 100.f/(float)inertia : 10000.f;
    // 95% of the transition in the stated time, with separate brake constants.
    s->up[0]=min1(k*(3.f*TICK/(48000.f*2.5f)));
    s->down[0]=min1(k*(3.f*TICK/(48000.f*4.f)));
    s->up[1]=min1(k*(3.f*TICK/(48000.f*.8f)));
    s->down[1]=min1(k*(3.f*TICK/(48000.f*1.2f)));
    if(!inertia) s->up[0]=s->up[1]=s->down[0]=s->down[1]=1.f;
    if(first) { s->dry=s->dry_target; s->wet=s->wet_target; }
}

// The right switch is UP in the existing LLFX host port. Only accepted
// presses while bound toggle speed; disabling the binding never stops the
// rotors or changes their current target. Cancellation only resyncs counters.
INLINE void speed_control(Rotary *s,const uint8_t *p,unsigned reset)
{
    RotaryControl *c=&s->control;
    unsigned manual=cap(p[SPEED],FAST), bind=p[LATCH]!=0;
    uint8_t presses=llfx_foot_presses(p,LLFX_FOOT_UP);
    unsigned changed=manual!=c->manual;
    if(!c->seen || changed) c->speed=manual;
    // On re-enable retain the selected speed, but resynchronize counters.
    if(c->seen && !reset && !changed && bind && c->bind &&
       c->cancel==p[LLFX_HOLD_CANCEL] && ((uint8_t)(presses-c->presses)&1u))
        c->speed=c->speed==SLOW ? FAST : SLOW;
    c->manual=manual; c->bind=bind; c->seen=1;
    c->presses=presses; c->cancel=p[LLFX_HOLD_CANCEL];
}

INLINE float sine(float phase)
{
    float y=lfo_sin(wrap1(phase));
    float a=y<0.f ? -y : y;
    return y+.225f*(y*a-y);
}

INLINE void trajectory(Rotary *s,unsigned band,unsigned first)
{
    Rotor *r=&s->r[band];
    unsigned full=s->mode==FULL;
    float phase=full ? s->r[0].phase : r->phase;
    float radius=s->doppler*(full ? 42.f : (band ? 42.f : 24.f));
    float depth=s->depth*(full ? .65f : (band ? .70f : .55f));
    float balance=1.f;
    if(!full) {
        if(band && s->balance<.5f) balance=2.f*s->balance;
        if(!band && s->balance>.5f) balance=2.f*(1.f-s->balance);
    }
    for(unsigned ch=0;ch<2;++ch) {
        float phi=wrap1(phase+(ch ? s->width : -s->width));
        float distance=sine(phi);
        // Distance and level share the rotor phase. Doppler=0 gives no
        // fixed wet delay, avoiding an unwanted dry/wet static comb.
        float d=radius*(1.f+distance);
        float a=balance*(1.f-depth*distance);
        if(first) { r->delay[ch]=d; r->amp[ch]=a; }
        r->dd[ch]=(d-r->delay[ch])*(1.f/TICK);
        r->da[ch]=(a-r->amp[ch])*(1.f/TICK);
    }
}

// Fixed +1.5 dB wet-only compensation at FAST, before the dry/wet mix.
// Follow treble rotor inertia, with at least a 50 ms settling ramp.
// Anchor each interpolated interval to its endpoint to avoid float drift.
#define FAST_GAIN 1.18850223f
INLINE void control_tick(Rotary *s)
{
    s->boost=s->boost_next;
    float target_gain=s->control.speed==FAST ? FAST_GAIN : 1.f;
    float alpha=target_gain>s->boost ? s->up[1] : s->down[1];
    if(alpha>.02f) alpha=.02f;
    float diff=target_gain-s->boost;
    s->boost_next=(diff<.00005f && diff>-.00005f) ? target_gain : s->boost+alpha*diff;
    s->boost_step=(s->boost_next-s->boost)*(1.f/TICK);
    for(unsigned b=0;b<2;++b) {
        Rotor *r=&s->r[b];
        float target=target_hz(b,s->control.speed,s->rate);
        r->hz+=(target-r->hz)*(target>r->hz?s->up[b]:s->down[b]);
        r->phase=wrap1(r->phase+r->hz*(TICK/48000.f));
    }
    trajectory(s,0,0);
    trajectory(s,1,0);
    s->tick=TICK;
}

INLINE float tap(const Rotary *s,unsigned band,float delay)
{
    // At most 84 samples. Bound the interpolation against rounding drift.
    if(delay<0.f) delay=0.f;
    if(delay>86.f) delay=86.f;
    unsigned d=(unsigned)delay;
    float f=delay-d;
    unsigned i=(s->write-d)&(RING-1);
    float a=d<s->valid ? s->ring[band][i] : 0.f;
    float b=d+1<s->valid ? s->ring[band][(i-1)&(RING-1)] : 0.f;
    return a+f*(b-a);
}

void llfx_process(void *state,const uint8_t *p,int32_t *pcm,unsigned frames)
{
    Rotary *s=state;
    unsigned first=!s->initialized || p[LLFX_RESET];
    configure(s,p,first);
    speed_control(s,p,first);
    if(first) {
        s->lp=0.f; s->write=s->valid=s->tick=0;
        s->r[0].phase=0.f; s->r[1].phase=.19f;
        s->r[0].hz=target_hz(0,s->control.speed,s->rate);
        s->r[1].hz=target_hz(1,s->control.speed,s->rate);
        s->boost=s->boost_next=s->control.speed==FAST ? FAST_GAIN : 1.f;
        s->boost_step=0.f;
        trajectory(s,0,1); trajectory(s,1,1);
        s->initialized=1;
    }
    for(unsigned i=0;i<frames;++i,pcm+=2) {
        if(!s->tick) control_tick(s);
        float x=(float)llfx_mono(pcm);
        s->lp+=s->crossover*(x-s->lp);
        s->ring[0][s->write]=s->lp;
        s->ring[1][s->write]=x-s->lp;
        if(s->valid<RING) ++s->valid;
        s->dry+=(s->dry_target-s->dry)*.004f;
        s->wet+=(s->wet_target-s->wet)*.004f;
        // Wet history warms up without exposing stale memory on reset.
        float warm=s->valid*(1.f/RING);
        float boost=s->boost+s->boost_step*(TICK+1-s->tick);
        float dry_gain=s->dry+s->wet*(1.f-warm);
        float wet_gain=s->wet*warm*boost;
        for(unsigned ch=0;ch<2;++ch) {
            float y=0.f;
            for(unsigned b=0;b<2;++b) {
                Rotor *r=&s->r[b];
                r->delay[ch]+=r->dd[ch];
                r->amp[ch]+=r->da[ch];
                y+=r->amp[ch]*tap(s,b,r->delay[ch]);
            }
            float in=(float)pcm[ch];
            pcm[ch]=pcm24(dry_gain*in+wet_gain*y);
        }
        s->write=(s->write+1)&(RING-1);
        --s->tick;
    }
}
