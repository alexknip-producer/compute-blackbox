// SPDX-License-Identifier: GPL-3.0-or-later
#include "dsp.h"

// DAFILTER: independently implemented sparse, time-varying cosine FIR.
// Algorithm reference: Niko Conte's Yah Filter (JSFX); no source copied.
// 48 kHz mono wet path, original left-channel selection, stereo dry path.
enum { TAPS=16, HISTORY=2304, TICK=16, FADE=256 };
typedef struct {
    float history[HISTORY], taper[TAPS], w[TAPS], dw[TAPS];
    float env, peak, position, base, depth, sens, attack, release, smooth;
    float gain, mix, gain_target, mix_target;
    unsigned cursor, valid, tap, next_tap, fade, tick, initialized, decay_key, key[4];
} Dafilter;
_Static_assert(sizeof(Dafilter)==9508, "DAFILTER manifest state size");

INLINE unsigned limit(unsigned x,unsigned hi) { return x>hi?hi:x; }
INLINE unsigned u16(const uint8_t *p) { return p[0]|((unsigned)p[1]<<8); }
INLINE float absf(float x) { return x<0.f?-x:x; }
INLINE float clampf(float x,float lo,float hi) { return x<lo?lo:x>hi?hi:x; }
INLINE float pole(unsigned ms)
{
    if(!ms) ms=1;
    return 1.f-exp2_control(-.480898347f/(float)ms);
}
INLINE float cosine(float phase)
{
    phase-=(int)phase;
    if(phase>.5f) phase=1.f-phase;
    float sign=1.f;
    if(phase>.25f) {phase=.5f-phase;sign=-1.f;}
    float x=phase*6.28318530718f, q=x*x;
    return sign*(1.f+q*(-.5f+q*(.041666666667f+q*(-.001388888889f+q*.0000248015873f))));
}
INLINE void set_weights(Dafilter *s,unsigned immediate)
{
    float c=cosine(s->position*(1.f/TAPS)), a=1.f,b=c;
    for(unsigned i=0;i<TAPS;++i) {
        float target=a*s->taper[i];
        if(immediate) {s->w[i]=target;s->dw[i]=0.f;}
        else s->dw[i]=(target-s->w[i])*(1.f/TICK);
        float next=2.f*c*b-a; a=b;b=next;
    }
}
// log2 on (0,1], computed on taper edits only. Avoid a .rodata table:
 // native LLFX objects must be relocation-free.
INLINE float taper_log2(float x)
{
    union { float value; unsigned bits; } m={x};
    int e=(int)((m.bits>>23)&255u)-127;
    m.bits=(m.bits&0x7fffffu)|0x3f800000u;
    float z=(m.value-1.f)/(m.value+1.f), z2=z*z;
    return (float)e+2.8853900818f*z*(1.f+z2*(.3333333333f+z2*(.2f+z2*(.1428571429f+z2*.1111111111f))));
}
INLINE void configure(Dafilter *s,const uint8_t *p)
{
    unsigned k0=llfx_clock_word(p,0),k1=llfx_clock_word(p,4);
    unsigned k2=llfx_clock_word(p,8),k3=llfx_clock_word(p,12);
    unsigned first=!s->initialized;
    if(!first && s->key[0]==k0 && s->key[1]==k1 && s->key[2]==k2 && s->key[3]==k3) return;
    s->key[0]=k0;s->key[1]=k1;s->key[2]=k2;s->key[3]=k3;
    unsigned decay=limit(u16(p+1),1200);
    if(first || decay!=s->decay_key) {
        float exponent=.01f*decay;
        for(unsigned i=0;i<TAPS;++i) {
            float e=taper_log2(1.f-(float)i*(1.f/TAPS))*exponent;
            s->taper[i]=e< -24.f?0.f:exp2_control(e);
        }
        s->decay_key=decay;
    }
    s->base=.1f*limit(p[3],150);
    s->smooth=pole(limit(u16(p+4),500));
    s->depth=.1f*limit(p[6],150)*(p[7]&1u?-1.f:1.f);
    // 0..100 maps to x1..x32; a normalized peak of 1 reaches full sweep.
    s->sens=exp2_control(.05f*limit(p[8],100));
    s->attack=pole(limit(p[9],100));
    s->release=pole(limit(u16(p+10),1000));
    s->gain_target=exp2_control(((int)limit(p[12],48)-24)*.166096405f);
    s->mix_target=.01f*limit(p[13],100);
    unsigned requested=limit(p[0],150);
    if(first) {
        s->cursor=s->valid=s->fade=s->tick=0;
        s->tap=s->next_tap=requested;
        s->env=s->peak=0.f;
        s->position=s->base;
        s->gain=s->gain_target;s->mix=s->mix_target;
        set_weights(s,1);
        s->initialized=1;
    }
    if(!s->fade && requested!=s->tap) {
        s->next_tap=requested;s->fade=FADE;
    }
}
INLINE void control_tick(Dafilter *s)
{
    float v=clampf(s->peak*s->sens,0.f,1.f);
    float d=v-s->env;
    s->env+=d*(d>0.f?s->attack:s->release);
    s->peak=0.f;
    float target=clampf(s->base+s->depth*s->env,0.f,15.f);
    d=target-s->position;
    s->position=absf(d)<.00001f?target:s->position+d*s->smooth;
    set_weights(s,0);
    s->tick=TICK;
}
INLINE float slew(float x,float target)
{
    float d=target-x;
    return absf(d)<.000001f?target:x+.015625f*d;
}
INLINE float fir(Dafilter *s,unsigned step)
{
    unsigned idx=s->cursor, offset=0;
    float acc=0.f;
    for(unsigned i=0;i<TAPS;++i) {
        if(offset<s->valid) acc+=s->history[idx]*s->w[i];
        offset+=step;
        idx=idx>=step?idx-step:idx+HISTORY-step;
    }
    return acc;
}
void llfx_process(void *state,const uint8_t *p,int32_t *pcm,unsigned frames)
{
    Dafilter *s=state;
    if(p[LLFX_RESET]) s->initialized=0;
    configure(s,p);
    for(unsigned n=0;n<frames;++n,pcm+=2) {
        float left=(float)pcm[0],right=(float)pcm[1];
        // Preserve the JSFX's left-input wet behavior; dry remains stereo.
        float pk=absf(left)*(1.f/LLFX_FS);
        if(pk>s->peak) s->peak=pk;
        if(!s->tick) control_tick(s);
        --s->tick;
        for(unsigned i=0;i<TAPS;++i) s->w[i]+=s->dw[i];
        if(++s->cursor==HISTORY) s->cursor=0;
        s->history[s->cursor]=left;
        if(s->valid<HISTORY) ++s->valid;
        s->mix=slew(s->mix,s->mix_target);
        s->gain=slew(s->gain,s->gain_target);
        float wet=fir(s,s->tap);
        if(s->fade) {
            float alpha=(float)(FADE+1-s->fade)*(1.f/FADE);
            wet+=alpha*(fir(s,s->next_tap)-wet);
            if(!--s->fade) {
                s->tap=s->next_tap;
                unsigned requested=limit(p[0],150);
                if(requested!=s->tap) {s->next_tap=requested;s->fade=FADE;}
            }
        }
        wet*=s->gain;
        if(s->mix>=1.f) pcm[0]=pcm[1]=pcm24(wet);
        else if(s->mix!=0.f) {
            pcm[0]=pcm24(left+s->mix*(wet-left));
            pcm[1]=pcm24(right+s->mix*(wet-right));
        }
    }
}
