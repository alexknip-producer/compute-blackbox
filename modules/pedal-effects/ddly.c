// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp.h"

// One full-rate PCM16 history, two fractional taps. Only the main tap is
// recirculated. Dry remains stereo. No allocation, libm or block-size latency.
enum { LINE=98162, MAX_TIME=96000, MIN_TIME=48, TICK=16, STATE_BYTES=196448 };
typedef struct {
    int16_t ring[LINE];
    unsigned write, age, ready, tick, random, wave, key[4], bpm;
    float base, base_target, spread, spread_target;
    float mix, mix_target, fb, fb_target;
    float lp, hp, lc, hc;
    float phase, increment, depth, amp, held, mod, mod_step;
} Ddly;
_Static_assert(sizeof(Ddly)<=STATE_BYTES, "DDLY state exceeds manifest");
INLINE unsigned u16(const uint8_t *p,unsigned n) { return p[n]|((unsigned)p[n+1]<<8); }
INLINE float clamp(float x,float lo,float hi) { return x<lo?lo:x>hi?hi:x; }
INLINE float smooth(float v,float target,float k)
{
    float d=target-v;
    if(d<.00001f && d>-.00001f) return target;
    return v+k*d;
}
INLINE float time_slew(float v,float target)
{
    float d=target-v;
    if(d<.001f && d>-.001f) return target;
    // Moving the read head (not crossfading) makes the pitch follow TIME.
    // Avoid reversing the read head on large upward changes.
    return v+clamp(.0008f*d,-3.f,.85f);
}
INLINE float random_value(Ddly *s)
{
    unsigned x=s->random;
    x^=x<<13; x^=x>>17; x^=x<<5;
    s->random=x;
    return (float)(x&65535u)*(2.f/65535.f)-1.f;
}
INLINE float shape(Ddly *s)
{
    float p=s->phase;
    if(s->wave==1) return p<.5f?1.f:-1.f;
    if(s->wave==2) return s->held;
    if(s->wave==3) {
        if(p<.85f) return -1.f+(2.f/.85f)*p;
        float t=(p-.85f)*(1.f/.15f);
        return 1.f-2.f*t*t*(3.f-2.f*t);
    }
    float y=lfo_sin(p);
    return y+.225f*(y*__builtin_fabsf(y)-y);
}
INLINE void mod_tick(Ddly *s)
{
    s->amp=smooth(s->amp,s->depth,.2f);
    if(s->depth==0.f && s->amp<.001f && __builtin_fabsf(s->mod)<.001f) {
        s->amp=s->mod=s->mod_step=0.f;
        s->tick=0;
        return;
    }
    s->phase+=s->increment;
    if(s->phase>=1.f) {
        s->phase-=1.f;
        if(s->wave==2) s->held=random_value(s);
    }
    float target=s->amp*shape(s);
    if(s->wave==1 || s->wave==2) target=s->mod+.19f*(target-s->mod);
    s->mod_step=(target-s->mod)*(1.f/TICK);
    s->tick=TICK;
}
INLINE float tap(const Ddly *s,float delay)
{
    unsigned n=(unsigned)delay;
    if(s->age<n) return 0.f;
    unsigned a=s->write>=n?s->write-n:s->write+LINE-n;
    float x=s->ring[a], f=delay-(float)n;
    if(f!=0.f) {
        float y=s->age>n?s->ring[a?a-1:LINE-1]:0.f;
        x+=f*(y-x);
    }
    return x*(1.f/16384.f);
}
INLINE float soft_bound(float x)
{
    // Feedback can exceed unity, but its amplitude cannot grow unbounded.
    if(x>.75f) return clamp(.75f+.25f*(x-.75f),0.f,1.25f);
    if(x<-.75f) return clamp(-.75f+.25f*(x+.75f),-1.25f,0.f);
    return x;
}
INLINE float division_frames(unsigned div,unsigned bpm)
{
    // Same 18 straight/triplet/dotted values as the native clock service.
    unsigned group=div/6, note=div-group*6;
    float quarter=2880000.f/(float)bpm;
    float length=quarter*4.f/(float)(1u<<note);
    return group==1?length*(2.f/3.f):group==2?length*1.5f:length;
}
INLINE void configure(Ddly *s,const uint8_t *p)
{
    unsigned a=llfx_clock_word(p,0),b=llfx_clock_word(p,4);
    unsigned c=llfx_clock_word(p,8),d=llfx_clock_word(p,12);
    unsigned bpm=p[6]?llfx_master_bpm(p):LLFX_DEFAULT_BPM;
    if(bpm<LLFX_MIN_BPM || bpm>LLFX_MAX_BPM) bpm=LLFX_DEFAULT_BPM;
    if(s->ready && s->key[0]==a && s->key[1]==b && s->key[2]==c &&
       s->key[3]==d && s->bpm==bpm) return;
    s->key[0]=a; s->key[1]=b; s->key[2]=c; s->key[3]=d; s->bpm=bpm;
    unsigned div=p[2]>17?17:p[2];
    s->base_target=clamp(p[6]?division_frames(div,bpm):48.f*u16(p,0),MIN_TIME,MAX_TIME);
    s->fb_target=.01f*clamp(p[3],0.f,110.f);
    s->mix_target=.01f*clamp(p[4],0.f,100.f);
    s->spread_target=14.4f*clamp(p[5],0.f,100.f);
    float hi=clamp(u16(p,7),1000.f,20000.f);
    float lo=clamp(u16(p,9),20.f,1000.f);
    // One-pole coefficients at control rate; endpoints bypass exactly.
    s->lc=hi>=20000.f?1.f:1.f-exp2_control(-hi*.00018884834f);
    s->hc=lo<=20.f?0.f:1.f-exp2_control(-lo*.00018884834f);
    // The previously unused high bit of the depth byte is the new rate LSB.
    // A v1 packed snapshot therefore decodes to rate*2, preserving its Hz.
    s->depth=12.f*clamp(p[11]&127u,0.f,60.f);
    float rate=.05f*exp2_control(clamp(llfx_bits(p,95,9),0.f,160.f)*.0540241012f);
    s->increment=rate*(TICK/48000.f);
    s->wave=p[13]&3u;
    if(!s->ready) {
        s->ready=1;
        s->base=s->base_target; s->spread=s->spread_target;
        s->fb=s->fb_target; s->mix=s->mix_target;
        s->write=s->age=s->tick=0;
        s->lp=s->hp=s->phase=s->mod=s->mod_step=0.f;
        s->amp=s->depth;
        s->random=0x5da83f29u;
        s->held=random_value(s);
    }
}
void llfx_process(void *state,const uint8_t *p,int32_t *pcm,unsigned frames)
{
    Ddly *s=state;
    if(p[LLFX_RESET]) s->ready=0;
    configure(s,p);
    float base=s->base, spread=s->spread, fb=s->fb, mix=s->mix;
    for(unsigned i=0;i<frames;++i,pcm+=2) {
        if(base!=s->base_target) base=time_slew(base,s->base_target);
        if(spread!=s->spread_target) spread=smooth(spread,s->spread_target,.002f);
        if(fb!=s->fb_target) fb=smooth(fb,s->fb_target,.01f);
        if(mix!=s->mix_target) mix=smooth(mix,s->mix_target,.01f);
        if(s->depth!=0.f || s->amp!=0.f || s->mod!=0.f) {
            if(!s->tick) mod_tick(s);
            if(s->tick) { s->mod+=s->mod_step; --s->tick; }
        }
        float length=clamp(base+s->mod,MIN_TIME,MAX_TIME+720.f);
        float l=tap(s,length);
        float r=spread==0.f?l:tap(s,length+spread);
        float feed=l;
        if(fb!=0.f) {
            if(s->lc<1.f) { s->lp+=s->lc*(feed-s->lp); feed=s->lp; }
            else s->lp=feed;
            if(s->hc>0.f) { s->hp+=s->hc*(feed-s->hp); feed-=s->hp; }
            else s->hp=0.f;
            feed=fb*soft_bound(feed);
        } else { feed=0.f; s->lp=l; s->hp=0.f; }
        float input=(float)llfx_mono(pcm)*(1.f/LLFX_FS);
        // Truncate toward zero, preventing PCM16 quantization limit cycles.
        float q=clamp((input+feed)*16384.f,-32767.f,32767.f);
        s->ring[s->write]=(int16_t)q;
        if(++s->write==LINE) s->write=0;
        if(s->age<LINE) ++s->age;
        if(mix!=0.f) {
            float dry=1.f-mix, wet=mix*LLFX_FS;
            pcm[0]=pcm24(dry*(float)pcm[0]+wet*l);
            pcm[1]=pcm24(dry*(float)pcm[1]+wet*r);
        }
    }
    s->base=base; s->spread=spread; s->mix=mix; s->fb=fb;
}
