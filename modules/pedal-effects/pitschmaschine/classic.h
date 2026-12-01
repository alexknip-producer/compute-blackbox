// SPDX-License-Identifier: GPL-3.0-or-later
// One decimated period tracker covers low B bass through the guitar's high frets.
#define YIN_CLASSIC_RANGE
#include "../polyharm/yin.h"
#undef YIN_CLASSIC_RANGE

typedef struct {
    Yin tracker;
    float phase, period, offset[2];
} Classic;

INLINE float classic_voice(Classic *c,History *history,unsigned w,float input,
                           float ratio,float blend,unsigned valid,int stale)
{
    float period=yin_feed(&c->tracker,input,0);
    if (period>=0.f) c->period=period;
    if (!blend) return input;
    const float width=320.f;
    float old=c->phase, a=wrap1(old+(1.f-ratio)/width), b=wrap1(a+.5f);
    float d0=3.f+a*width, d1=3.f+b*width;
    if ((old<.5f)!=(a<.5f)) {
        // Reset the inaudible head at a whole number of measured cycles
        // from the sounding head. Each head keeps the requested read speed.
        unsigned head=__builtin_fabsf(old-a)>.5f ? 0 : 1;
        float delta=head ? d0+c->offset[0]-d1 : d1+c->offset[1]-d0;
        float offset=0.f;
        if (c->period>0.f) {
            offset=delta-(int)(delta/c->period)*c->period;
            if (offset<0.f) offset+=c->period;
        }
        c->offset[head]=offset;
    }
    c->phase=a;
    d0+=c->offset[0]; d1+=c->offset[1];
    float left=stale ? refilling_read(history,w,d0,valid) : pitch_read(history,w,d0);
    float right=stale ? refilling_read(history,w,d1,valid) : pitch_read(history,w,d1);
    float gain=lfo_sin(.5f*a);
    return right+gain*gain*(left-right);
}
