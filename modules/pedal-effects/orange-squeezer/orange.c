// SPDX-License-Identifier: GPL-3.0-or-later
// Dan Armstrong Orange Squeezer, component values and swing from DryBell DM1044.
#include "../dsp.h"

typedef struct {
    float input_cap, coupling_cap, envelope;
    float sensitivity, volume, dry;
    unsigned initialized;
} Orange;
_Static_assert(sizeof(Orange)==28, "manifest state size");

void llfx_process(void *state,const uint8_t *p,int32_t *pcm,unsigned frames)
{
    Orange *s=state;
    // The nominal sensitivity assumes 1 V peak at digital full scale.
    float comp=p[0]*.02f;
    float sensitivity=.03125f+.96875f*comp*comp*comp*comp;
    float volume=p[1]*.004f, dry=p[2]*.01f;
    if (!s->initialized) {
        s->sensitivity=sensitivity; s->volume=volume; s->dry=dry;
        s->initialized=1;
    }
    for (unsigned i=0;i<frames;++i,pcm+=2) {
        s->sensitivity+=(sensitivity-s->sensitivity)*.01f;
        s->volume+=(volume-s->volume)*.01f;
        s->dry+=(dry-s->dry)*.01f;
        float input=llfx_mono(pcm)*(1.f/8388608.f);
        // R2 (82k) feeds the parallel input bias and the 2N5457 channel.
        // Its small-signal conductance rises with detected gate overdrive.
        float across=input-s->input_cap;
        float node=across/(1.42f+18.f*s->envelope);
        s->input_cap+=(across-node)*.00539f; // C1 47n, current through R2
        float ac=node-s->coupling_cap;
        s->coupling_cap+=ac*.00208f; // C2 47n into R1 || R5
        float amp=23.f*ac; // 1 + 220k/10k
        amp=amp>3.f ? 3.f : amp< -4.2f ? -4.2f : amp;
        // Positive half-wave Ge detector after the amplifier and before Volume.
        float diode=amp*s->sensitivity-.16f-s->envelope;
        if (diode>0.f) s->envelope+=.0034662f*diode;
        s->envelope-=.00010416f*s->envelope;
        float wet=amp*s->volume*8388608.f;
        pcm[0]=pcm24(wet+s->dry*pcm[0]);
        pcm[1]=pcm24(wet+s->dry*pcm[1]);
    }
}
