// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp.h"

// Streaming fractional delay at 48 kHz, independent mono/stereo feedback.
// 20 ms maximum delay, 1024-sample rings; no division or trig at audio rate.
enum { RING=1024, MASK=1023, TICK=16 };
typedef struct {
    float ring[RING];
    float delay, step, low, dc;
} Channel;
typedef struct {
    Channel ch[2];
    unsigned write, age;
    float phase, drift_phase, rate_hz, manual, depth, offset, drift;
    float feedback, damp, dry, wet;
    float fb_target, damp_target, dry_target, wet_target;
    unsigned key[3], channels, wave, tick;
} Flanger;
_Static_assert(sizeof(Flanger)==8316, "manifest state size");

INLINE unsigned bounded(unsigned n,unsigned hi) { return n>hi?hi:n; }

INLINE float lfo(unsigned wave,float phase)
{
    if(wave==0) return phase<.5f ? 2.f*phase : 2.f-2.f*phase;
    if(wave==1) return .5f+.5f*lfo_sin(phase);
    if(wave==2) return phase;
    return 1.f-phase;
}

INLINE float target(const Flanger *s,float phase)
{
    return s->manual+s->depth*lfo(s->wave,phase);
}

INLINE void reset_feedback(Channel *c)
{
    c->low=0.f; c->dc=0.f;
}

INLINE void configure(Flanger *s,const uint8_t *p)
{
    unsigned a=llfx_clock_word(p,0),b=llfx_clock_word(p,4),c=llfx_clock_word(p,8);
    if(s->channels && s->key[0]==a && s->key[1]==b && s->key[2]==c) return;
    unsigned first=!s->channels, channels=1u+(p[8]&1u);
    unsigned structural=first || channels!=s->channels;
    s->key[0]=a; s->key[1]=b; s->key[2]=c;
    s->channels=channels;
    s->rate_hz=.02f*exp2_control(bounded(p[0],100)*.105507468f);
    unsigned manual=bounded(p[2],100);
    if(manual<1) manual=1;
    s->manual=4.8f*manual;
    s->depth=4.8f*bounded(p[1],100);
    s->fb_target=((int)bounded(p[3],200)-100)*.011f;
    // 0 is an exact bypass of the damping LPF. At 100 the cutoff is
    // approximately 390 Hz; damping increases nonlinearly.
    float d=.01f*bounded(p[4],100);
    s->damp_target=1.f-.95f*d*(2.f-d);
    float gain=exp2_control(((int)bounded(p[11],24)-12)*.166096405f);
    float mix=.01f*bounded(p[5],100);
    s->dry_target=gain*(1.f-mix);
    s->wet_target=gain*mix*(p[6]&1u?-1.f:1.f);
    s->wave=p[7]&3u;
    s->offset=bounded(p[9],180)*(1.f/360.f);
    s->drift=.01f*bounded(p[10],10);
    if(!s->drift) s->drift_phase=0.f;
    if(first) {
        s->feedback=s->fb_target; s->damp=s->damp_target;
        s->dry=s->dry_target; s->wet=s->wet_target;
    }
    if(structural) {
        s->age=s->write=0;
        reset_feedback(&s->ch[0]); reset_feedback(&s->ch[1]);
        s->tick=0;
        s->ch[0].delay=target(s,s->phase);
        s->ch[1].delay=target(s,wrap1(wrap1(s->phase+s->offset)+s->drift_phase));
    }
}

INLINE void next_tick(Flanger *s,float inc)
{
    s->phase=wrap1(s->phase+inc);
    s->ch[0].step=(target(s,s->phase)-s->ch[0].delay)*(1.f/TICK);
    if(s->channels==2) {
        s->drift_phase=wrap1(s->drift_phase+inc*s->drift);
        float phase=wrap1(wrap1(s->phase+s->offset)+s->drift_phase);
        s->ch[1].step=(target(s,phase)-s->ch[1].delay)*(1.f/TICK);
    }
    s->tick=TICK;
}

INLINE float slew(float value,float target)
{
    float d=target-value;
    if(d<1.e-6f && d>-1.e-6f) return target;
    return value+.015625f*d;
}

INLINE float delay_sample(Channel *c,unsigned write,unsigned age,float x,float delay,float feedback,float damp)
{
    unsigned n=(unsigned)delay;
    float frac=delay-(float)n;
    unsigned a=(write-n)&MASK;
    // Read valid history only, including after a mono/stereo change.
    float first=age>=n?c->ring[a]:0.f;
    float second=age>n?c->ring[(a-1u)&MASK]:0.f;
    float y=first+frac*(second-first);
    float feed=0.f;
    if(feedback!=0.f) {
        // DC blocker in the loop, then a one-pole damping filter.
        c->dc+=.002f*(y-c->dc);
        float hp=y-c->dc;
        if(damp>=1.f) c->low=hp;
        else c->low+=damp*(hp-c->low);
        feed=c->low;
        // Soft knee permits self-oscillation while bounding the loop.
        const float knee=.5f*LLFX_FS, bound=.75f*LLFX_FS;
        if(feed>knee) {
            feed=knee+.125f*(feed-knee);
            if(feed>bound) feed=bound;
        } else if(feed<-knee) {
            feed=-knee+.125f*(feed+knee);
            if(feed<-bound) feed=-bound;
        }
        feed*=feedback;
    } else c->dc=c->low=0.f;
    c->ring[write]=x+feed;

    return y;
}

void llfx_process(void *state,const uint8_t *p,int32_t *pcm,unsigned frames)
{
    Flanger *s=state;
    if(p[LLFX_RESET]) {
        s->channels=0; s->phase=s->drift_phase=0.f;
    }
    configure(s,p);
    float hz=llfx_sync_hz(p,s->rate_hz);
    if(hz>60.f) hz=60.f;
    float inc=hz*(TICK/48000.f);
    unsigned stereo=s->channels==2;
    Channel *l=&s->ch[0], *r=&s->ch[1];
    float dry=s->dry, wet=s->wet, fb=s->feedback, damp=s->damp;
    unsigned write=s->write, age=s->age;
    for(unsigned i=0;i<frames;++i,pcm+=2) {
        if(!s->tick) next_tick(s,inc);
        --s->tick;
        if(dry!=s->dry_target) dry=slew(dry,s->dry_target);
        if(wet!=s->wet_target) wet=slew(wet,s->wet_target);
        if(fb!=s->fb_target) fb=slew(fb,s->fb_target);
        if(damp!=s->damp_target) damp=slew(damp,s->damp_target);
        l->delay+=l->step;
        float left=delay_sample(l,write,age,stereo?(float)pcm[0]:(float)llfx_mono(pcm),
                                l->delay,fb,damp);
        float right=left;
        if(stereo) {
            r->delay+=r->step;
            right=delay_sample(r,write,age,(float)pcm[1],r->delay,fb,damp);
        }
        write=(write+1)&MASK;
        if(age<RING) ++age;
        if(dry!=1.f || wet!=0.f) {
            pcm[0]=pcm24(dry*(float)pcm[0]+wet*left);
            pcm[1]=pcm24(dry*(float)pcm[1]+wet*right);
        }
    }
    s->write=write; s->age=age;
    s->dry=dry; s->wet=wet; s->feedback=fb; s->damp=damp;
}
