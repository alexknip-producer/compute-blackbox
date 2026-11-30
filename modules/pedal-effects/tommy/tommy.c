// SPDX-License-Identifier: GPL-3.0-or-later
// Timmy / Aion Termina, nominal 9 V JRC4558. AC volts, kOhms, mA.
#include "../dsp.h"
#define GC(nF) (.048f*(nF))  // backward-Euler capacitor conductance
typedef struct {
    float coupling,bass39,bass1,local100,tone10,second22,global,output_dc;
    float bass_g,bass_inv,tone_k,global_g,global_k,rf_g;
    unsigned config;
} Tommy;
_Static_assert(sizeof(Tommy)==60,"manifest state size");

INLINE float rail(float v)
{
    return v>3.f ? 3.f : v< -3.f ? -3.f : v;
}

// Invert i = g*v + device_current(v) directly on each continuous segment.
// g includes the gain pot, local capacitor and reflected second-stage load.
// Slopes are mA/V. The diode-connected MOS channels use a higher threshold
// and increasing transconductance. Opposed body diodes are isolated.
INLINE float feedback_voltage(float i,float g,unsigned clip)
{
    float a=__builtin_fabsf(i);
    float count=clip==1 && i<0.f ? 1.f : 2.f;
    float knee=clip==2 ? 1.50f : .36f*count;
    float width=clip==2 ? .50f : .12f*count;
    float slope=clip==2 ? .15f : .065f/count;
    float extra=a-g*knee;
    float v;
    if (extra<=0.f) v=a/g;
    else if (extra<=(g+slope)*width) v=knee+extra/(g+slope);
    else {
        extra-=(g+slope)*width;
        v=knee+width+extra/(g+(clip==2 ? .85f : 2.4f/count));
    }
    return i<0.f ? -v : v;
}

void llfx_process(void *state,const uint8_t *p,int32_t *pcm,unsigned frames)
{
    Tommy *s=state;
    unsigned key=1u+p[0]+(p[1]<<7)+(p[2]<<14)+(p[6]<<21);
    if (key!=s->config) {
        float gain=p[0]*.01f, bass=1.f-p[1]*.01f;
        s->rf_g=1.f/(3.3f+1000.f*gain*gain*gain);
        s->bass_g=1.f/(50.f*bass*bass+1.f/GC(1000.f));
        s->bass_inv=1.f/(1.f/3.3f+GC(39.f)+s->bass_g);
        s->tone_k=1.f/(1.f+GC(10.f)*(1.f+.5f*(100-p[2])));
        float c=p[6]==1 ? 2.2f : 220.f;
        s->global_g=p[6] ? 1.f/(47.f+1.f/GC(c)) : 0.f;
        s->global_k=s->global_g/GC(c);
        s->config=key;
    }
    const float k2=1.f/(1.f+10.f*GC(2.2f));
    float path=s->tone_k*(1.f+k2);
    float local=s->rf_g+GC(.1f);
    float g=local+path*s->global_g;
    float volume=p[3]*.01f*4194304.f, dry=p[4]*.01f;
    for (unsigned j=0;j<frames;++j,pcm+=2) {
        float in=llfx_mono(pcm)*(1.f/8388608.f);
        s->coupling+=.001046f*(in-s->coupling); // 39 nF, 510k
        float x=in-s->coupling;
        // Virtual-earth leg: 3k3 into 39n || (BASS + 1u).
        float node=(x/3.3f+GC(39.f)*s->bass39+s->bass_g*s->bass1)*s->bass_inv;
        s->bass39=node;
        s->bass1+=s->bass_g/GC(1000.f)*(node-s->bass1);
        float demand=(x-node)/3.3f+GC(.1f)*s->local100;
        // y2 = intercept + path*v, v = y1-x. Close the extra RC loop
        // on this sample before solving for the conducting diode segment.
        float intercept=path*x+(1.f+k2)*(1.f-s->tone_k)*s->tone10+(1.f-k2)*s->second22;
        float v=feedback_voltage(demand+s->global_g*(x+s->global-intercept),g,p[5]);
        float y2=intercept+path*v;
        if (s->global_g && __builtin_fabsf(y2)>3.f)
            v=feedback_voltage(demand+s->global_g*(x+s->global-rail(y2)),local,p[5]);
        float y1=rail(x+v);
        s->local100=y1-x;
        s->tone10+=s->tone_k*(y1-s->tone10);
        s->second22+=k2*(s->tone10-s->second22);
        y2=rail(s->tone10+s->second22);
        if (p[6]) s->global+=s->global_k*(y2-x-s->global);
        else s->global=0.f;
        s->output_dc+=.0008326f*(y2-s->output_dc);
        float wet=(y2-s->output_dc)*volume;
        pcm[0]=(int32_t)(wet+dry*pcm[0]);
        pcm[1]=(int32_t)(wet+dry*pcm[1]);
    }
}
