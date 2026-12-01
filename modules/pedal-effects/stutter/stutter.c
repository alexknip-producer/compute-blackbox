// SPDX-License-Identifier: GPL-3.0-only
#include "../dsp.h"
#include "volume.h"
#include "attack.h"

typedef struct {
    uint32_t phase;
    float fast, slow, envelope;
    unsigned cooldown;
    uint8_t sequence, armed;
    LlfxVolume volume;
} Stutter;
_Static_assert(sizeof(Stutter)==40,"state size");

void llfx_process(void *state,const uint8_t *p,int32_t *pcm,unsigned frames)
{
    Stutter *s=state;
    unsigned rate=p[0], mode=p[2];
    float hz=llfx_master_bpm(p)*(1u<<(rate%7))*(1.f/240.f);
    if (rate>=14) hz*=2.f/3.f;
    else if (rate>=7) hz*=1.5f;
    uint32_t step=(uint32_t)(hz*(4294967296.f/48000.f)+.5f);
    unsigned tap=frames;
    if (mode==2 && s->sequence!=p[LLFX_RETRIG_SEQ]) tap=llfx_retrig_offset(p,frames);
    s->sequence=p[LLFX_RETRIG_SEQ];
    float depth=p[1]*(.01f/4294967296.f);
    uint32_t reverse_mask=p[4]&1 ? UINT32_MAX : 0;
    if (!s->volume.phase) {
        s->armed=1;
        s->envelope=1.f-depth*reverse_mask;
    }
    llfx_volume_set(&s->volume,p[3]);
    for (unsigned i=0;i<frames;++i,pcm+=2) {
        if (mode==1 && llfx_input_attack(p,i,pcm,&s->fast,&s->slow,&s->cooldown,&s->armed)) {
            s->phase=0;
            s->armed=0;
            s->cooldown=LLFX_ATTACK_COOLDOWN;
        }
        if (i==tap) s->phase=0;
        // Limit gain discontinuities on wrap, retrigger and Depth edits.
        // The fastest supported descending ramp stays below this slope.
        const float slew=1.f/96.f;
        float delta=(1.f-depth*(s->phase ^ reverse_mask))-s->envelope;
        s->envelope+=delta>slew ? slew : delta< -slew ? -slew : delta;
        float gain=s->envelope*llfx_volume_tick(&s->volume);
        pcm[0]=pcm24(pcm[0]*gain);
        pcm[1]=pcm24(pcm[1]*gain);
        s->phase+=step;
    }
}
