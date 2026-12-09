// SPDX-License-Identifier: GPL-3.0-only
#include "llfx.h"

enum { RAMP=64, DEFAULT_KEY=1+24+(100<<6)+(50<<14) };
typedef struct {
    float a[4], target[4], step[4];
    unsigned key, remaining;
} StereoTool;

#define INLINE static inline __attribute__((always_inline))

// All transcendental work is replaced by bounded control-rate arithmetic.
INLINE float db_gain(unsigned g)
{
    unsigned n=g<24 ? 24-g : g-24;
    float base=g<24 ? .8912509381f : 1.1220184543f, result=1.f;
    while(n) {
        if(n&1u) result*=base;
        n>>=1;
        if(n) base*=base;
    }
    return result;
}

INLINE float balance(unsigned distance)
{
    if(!distance) return 1.f;
    if(distance>=50) return 0.f;
    float x=(float)distance*.03141592653589793f, t=x*x;
    return 1.f+t*(-.5f+t*(.041666666667f+t*(-.001388888889f+
           t*(.0000248015873f-t*.000000275573192f))));
}

INLINE void configure(StereoTool *s,const uint8_t *p)
{
    unsigned g=p[0], w=p[1], pan=p[2], ms=p[3]&1u, il=p[4]&1u, ir=p[5]&1u;
    if(g>48) g=48;
    if(w>200) w=200;
    if(pan>100) pan=100;
    unsigned key=1+g+(w<<6)+(pan<<14)+(ms<<21)+(il<<22)+(ir<<23);
    if(key==s->key) return;
    float gain=db_gain(g), side=(float)w*.01f;
    float direct=gain*(.5f+.5f*side), cross=gain*(.5f-.5f*side);
    float l=pan>50 ? balance(pan-50) : 1.f;
    float r=pan<50 ? balance(50-pan) : 1.f;
    float a=l*direct, b=l*cross, c=r*cross, d=r*direct;
    if(ms) {
        const float k=.7071067811865475f;
        s->target[0]=(a+c)*k; s->target[1]=(b+d)*k;
        s->target[2]=(a-c)*k; s->target[3]=(b-d)*k;
    } else {
        s->target[0]=a; s->target[1]=b; s->target[2]=c; s->target[3]=d;
    }
    if(il) { s->target[0]=-s->target[0]; s->target[1]=-s->target[1]; }
    if(ir) { s->target[2]=-s->target[2]; s->target[3]=-s->target[3]; }
    for(unsigned i=0;i<4;++i) {
        if(!s->key) s->a[i]=s->target[i];
        s->step[i]=(s->target[i]-s->a[i])*(1.f/RAMP);
    }
    s->remaining=s->key ? RAMP : 0;
    s->key=key;
}

void llfx_process(void *state,const uint8_t *p,int32_t *pcm,unsigned frames)
{
    StereoTool *s=state;
    configure(s,p);
    for(unsigned i=0;i<frames;++i) {
        if(s->remaining) {
            --s->remaining;
            for(unsigned j=0;j<4;++j)
                s->a[j]=s->remaining ? s->a[j]+s->step[j] : s->target[j];
        }
        // Bypass the float conversion in the identity state, including all
        // guard bits. The remainder of this block is already the dry input.
        if(!s->remaining && s->key==DEFAULT_KEY) return;
        float l=(float)pcm[2*i], r=(float)pcm[2*i+1];
        pcm[2*i]=llfx_audio_sample(s->a[0]*l+s->a[1]*r);
        pcm[2*i+1]=llfx_audio_sample(s->a[2]*l+s->a[3]*r);
    }
}
