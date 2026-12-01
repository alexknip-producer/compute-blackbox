// SPDX-License-Identifier: GPL-3.0-only
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../modules/ettorebox/oktamat.c"

enum { RATE=48000, DMA=8 };
static const float b0=30.8677f, e1=41.2034f;
static uint8_t knobs[]={0,50,0,0,40,0,UNISON};

static float feed(px_engine *state,float hz,unsigned at,unsigned frames,float harmonic)
{
    float energy=0.f;
    for (unsigned i=0;i<frames;i+=DMA) {
        int32_t pcm[2*DMA];
        for (unsigned j=0;j<DMA;++j) {
            float phase=(float)(at+i+j)*hz*(6.2831853f/RATE);
            float x=.12f*sinf(phase)+harmonic*sinf(2.f*phase+.4f)+.03f*sinf(3.f*phase);
            pcm[2*j]=pcm[2*j+1]=(int32_t)(8388608.f*x);
        }
        llfx_process(state,knobs,pcm,DMA);
        for (unsigned j=0;j<DMA;++j) {
            assert(pcm[2*j]==pcm[2*j+1]);
            float x=pcm[2*j]/8388608.f;
            energy+=x*x;
        }
    }
    return sqrtf(energy/frames);
}

static void check_pitch(px_engine *s,float expected)
{
    assert(s->period && fabsf(RATE/(float)s->period-expected)<.04f*expected);
}

static void check_dividers(void)
{
    px_engine s={0};
    feed(&s,b0,0,4800,.288f);
    check_pitch(&s,b0);
    unsigned toggles=0, toggles2=0;
    for (unsigned t=4800;t<52800;t+=DMA) {
        int div=s.divider, div2=s.divider2;
        feed(&s,b0,t,DMA,.288f);
        toggles+=div!=s.divider;
        toggles2+=div2!=s.divider2;
    }
    assert(toggles>=30 && toggles<=32 && toggles2>=15 && toggles2<=16);
    feed(&s,82.4069f,0,4800,.24f);
    check_pitch(&s,82.4069f);
    feed(&s,b0,0,5760,.288f);
    check_pitch(&s,b0);
}

static void check_floor(void)
{
    px_engine s={0};
    knobs[FLOOR]=5; // E1
    knobs[BELOW]=CUT;
    feed(&s,e1,0,12000,.10f);
    check_pitch(&s,e1);
    assert(s.fade==0.f);

    unsigned t=0;
    while (s.fade==0.f && t<7200) {
        feed(&s,b0,t,DMA,.10f);
        t+=DMA;
    }
    assert(s.fade>0.f && s.fade<=DMA/240.f+.0001f);
    for (unsigned i=0;i<240;i+=DMA) {
        float old=s.fade;
        feed(&s,b0,t+i,DMA,.10f);
        assert(s.fade>=old && s.fade-old<=DMA/240.f+.0001f);
    }
    assert(s.fade>.999f);
    feed(&s,b0,t+240,12000,0.f);
    float cut=feed(&s,b0,t+12240,24000,0.f);
    check_pitch(&s,b0);
    assert(cut<.0005f);

    for (unsigned behavior=UNISON;behavior<=DRIVE;++behavior) {
        px_engine only1={0}, both={0}, silent={0};
        knobs[BELOW]=behavior;
        knobs[OCT1]=100;
        feed(&only1,b0,0,24000,0.f);
        float first=feed(&only1,b0,24000,24000,0.f);
        knobs[OCT2]=100;
        feed(&both,b0,0,24000,0.f);
        assert(first>.04f && fabsf(feed(&both,b0,24000,24000,0.f)-first)<.0001f);
        knobs[OCT1]=knobs[OCT2]=0;
        assert(feed(&silent,b0,0,24000,0.f)==0.f);
    }
    knobs[OCT1]=50;
    feed(&s,e1,0,12000,.10f);
    check_pitch(&s,e1);
    assert(s.fade==0.f);
}

static void check_dry_and_up(void)
{
    px_engine floor_on={0}, floor_off={0}, dry_state={0};
    knobs[DRY]=100;
    knobs[OCT1]=knobs[OCT2]=knobs[UP]=0;
    int32_t stereo[]={20001,-80000,-100777,1000000};
    int32_t dry[4];
    memcpy(dry,stereo,sizeof stereo);
    llfx_process(&dry_state,knobs,stereo,2);
    for (unsigned i=0;i<4;++i) assert(abs(stereo[i]-dry[i])<=1);
    knobs[DRY]=0;
    knobs[UP]=50;
    for (unsigned i=0;i<24000;i+=DMA) {
        knobs[FLOOR]=5;
        float with_floor=feed(&floor_on,b0,i,DMA,.0f);
        knobs[FLOOR]=0;
        float without=feed(&floor_off,b0,i,DMA,.0f);
        assert(with_floor==without);
    }
    assert(floor_on.fade==1.f && floor_off.fade==0.f);
}

int main(void)
{
    check_dividers();
    check_floor();
    check_dry_and_up();
    puts("PASS OKTAMAT B0, stronger second harmonic, note changes, dividers, FLOOR ramp, CUT/UNISON/DRIVE, stereo dry and UP");
}
