// SPDX-License-Identifier: GPL-3.0-only
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../modules/pedal-effects/sc-02maschine/sc-02maschine.c"

static void control_tick(Stimm *s, const uint8_t *p)
{
    for (unsigned i=0; i<PERIOD; i+=8) {
        int32_t pcm[16]={0};
        llfx_process(s,p,pcm,8);
    }
}

static void auto_talk(void)
{
    Stimm s={0};
    uint8_t p[LLFX_PROCESS_BYTES]={2,0,TALK_AUTO,100,12,68,0,2,50,100,0,24,2,100};
    int32_t peaks[8]={2000000};
    const int32_t *peak_ptr=peaks;
    memcpy(p+24,&peak_ptr,sizeof peak_ptr);
    p[LLFX_BPM]=120; // Quarter note, two full cycles per second.
    float from=25.f*(locus(p[0])&255);
    float to=25.f*(locus(p[1])&255);
    for (unsigned i=0; i<=500; ++i) {
        control_tick(&s,p);
        float t=1.f-2.f*fabsf(i/500.f-.5f);
        assert(fabsf(s.hz[0]-blend(from,to,t))<.04f);
        assert(!s.moving && !s.cooldown && s.armed);
    }

    p[1]=p[0];
    for (unsigned i=0; i<510; ++i) {
        control_tick(&s,p);
        assert(s.hz[0]==from);
    }

    p[2]=0;
    p[0]=p[1]=RANDOM_PHONE;
    memset(peaks,0,sizeof peaks);
    control_tick(&s,p);
    uint32_t expected=s.rng;
    draw(&expected);
    draw(&expected);
    p[2]=TALK_AUTO;
    control_tick(&s,p);
    assert(s.rng==expected);
    assert(s.hz[0]==25.f*(s.grid_a&255));
    unsigned b=s.grid_b;
    p[0]=4;
    control_tick(&s,p);
    p[0]=RANDOM_PHONE;
    draw(&expected);
    control_tick(&s,p);
    assert(s.rng==expected && s.grid_b==b);

    // Check straight, dotted, triplet and free-running rates at the same BPM.
    const unsigned rates[]={2,8,14,18,118};
    const float hz[]={2.f,3.f,4.f/3.f,.05f,10.f};
    p[6]=6; // S&H uses its own RNG, rate and phase.
    float shift_phase=s.phase;
    for (unsigned i=0; i<sizeof rates/sizeof rates[0]; ++i) {
        p[12]=rates[i];
        float phase=s.auto_phase;
        control_tick(&s,p);
        assert(fabsf(s.auto_phase-wrap1(phase+hz[i]*.001f))<.000001f);
        assert(s.rng==expected);
    }
    assert(fabsf(s.phase-wrap1(shift_phase+5*rate_hz(p,p[5])*.001f))<.000001f);
    puts("PASS AUTO TALK endpoints, triangle, equal phonemes, Random, BPM and independent Shift at DMA8");
}

static void auto_random(unsigned a, unsigned b, unsigned slew)
{
    Stimm s={0};
    uint8_t p[LLFX_PROCESS_BYTES]={a,b,TALK_AUTO,50,12,68,0,2,50,100,0,24,118,slew};
    control_tick(&s,p);
    unsigned changed_a=0, changed_b=0;
    for (unsigned i=0; i<2000; ++i) {
        float phase=s.auto_phase;
        unsigned grid_a=s.grid_a, grid_b=s.grid_b;
        uint32_t expected=s.rng;
        float t=slew ? 1.f-2.f*fabsf(phase-.5f) :
                       (phase>=.25f && phase<.75f ? 1.f : 0.f);
        float expected_hz=25.f*blend(grid_a&255,grid_b&255,t);
        control_tick(&s,p);
        int turn_at_a=s.auto_phase<phase;
        int turn_at_b=phase<.5f && s.auto_phase>=.5f;
        if ((turn_at_a && b==RANDOM_PHONE) || (turn_at_b && a==RANDOM_PHONE))
            draw(&expected);
        assert(s.rng==expected);
        assert((turn_at_a && b==RANDOM_PHONE) || s.grid_b==grid_b);
        assert((turn_at_b && a==RANDOM_PHONE) || s.grid_a==grid_a);
        assert(fabsf(s.hz[0]-expected_hz)<.001f);
        if (!slew && s.hard_step) assert(s.pole[0].last_hz==s.hz[0]);
        changed_a+=s.grid_a!=grid_a;
        changed_b+=s.grid_b!=grid_b;
    }
    assert((a==RANDOM_PHONE) ? changed_a>10 : changed_a==0);
    assert((b==RANDOM_PHONE) ? changed_b>10 : changed_b==0);
}

static void auto_slew(void)
{
    const float phases[]={0.f,.125f,.1875f,.25f,.3125f,.375f,.5f,.625f,.6875f,.75f,.8125f,.875f};
    const float halfway[]={0.f,0.f,.25f,.5f,.75f,1.f,1.f,1.f,.75f,.5f,.25f,0.f};
    const float stepped[]={0.f,0.f,0.f,1.f,1.f,1.f,1.f,1.f,1.f,0.f,0.f,0.f};
    Stimm s={0};
    uint8_t p[LLFX_PROCESS_BYTES]={2,0,TALK_AUTO,50,12,68,0,2,50,100,0,24,118,50};
    control_tick(&s,p);
    float a=25.f*(locus(p[0])&255), b=25.f*(locus(p[1])&255);
    for (unsigned i=0; i<sizeof phases/sizeof phases[0]; ++i) {
        p[13]=50;
        s.auto_phase=phases[i];
        control_tick(&s,p);
        assert(fabsf(s.hz[0]-blend(a,b,halfway[i]))<.001f);
        p[13]=0;
        s.auto_phase=phases[i];
        control_tick(&s,p);
        assert(fabsf(s.hz[0]-blend(a,b,stepped[i]))<.001f);
    }
    p[2]=0;
    control_tick(&s,p);
    assert(s.hz[0]==a && !s.hard_step);
    puts("PASS AUTO TALK SLEW 50% ramp and 0% step");
}

static void bank(void)
{
    for (unsigned phone=0;phone<RANDOM_PHONE;++phone) {
        for (unsigned shift=0;shift<=24;shift+=12) {
            Stimm a={0}, b={0};
            uint8_t p[LLFX_PROCESS_BYTES]={0,0,0,50,12,68,0,2,50,100,0,24,68,100};
            p[0]=phone; p[4]=shift;
            for (unsigned n=0;n<4800;n+=32) {
                int32_t x[64], y[64];
                for (unsigned i=0;i<64;i+=2) {
                    int32_t v=(int32_t)(180000.f*sinf((n+i/2)*.037f)+65000.f*sinf((n+i/2)*.149f));
                    x[i]=x[i+1]=y[i]=y[i+1]=v;
                }
                llfx_process(&a,p,x,32);
                for (unsigned i=0;i<32;i+=8) llfx_process(&b,p,y+i*2,8);
                assert(!memcmp(x,y,sizeof x));
                for (unsigned j=0;j<5;++j) {
                    assert(isfinite(a.pole[j].last));
                    assert(a.hz[j]>0.f && a.hz[j]<12000.f);
                }
            }
            unsigned word=locus(phone);
            float scale=exp2_control(((int)shift-12)/12.f);
            for(unsigned j=0;j<4;++j)
                assert(fabsf(a.hz[j]-25.f*((word>>(8*j))&255)*scale)<.01f);
        }
    }
    puts("PASS all 33 SC-02 vowels: formant centres, shift, finite state, DMA8/32 parity");
}

int main(void)
{
    bank();
    auto_talk();
    auto_slew();
    auto_random(RANDOM_PHONE,0,100);
    auto_random(2,RANDOM_PHONE,100);
    auto_random(RANDOM_PHONE,RANDOM_PHONE,100);
    auto_random(RANDOM_PHONE,RANDOM_PHONE,0);
    puts("PASS SC-02 AUTO TALK random endpoints");
    Stimm s={0};
    uint8_t p[LLFX_PROCESS_BYTES]={2,0,27,50,12,68,0,2,50,0,0,24,68,100};
    int32_t peaks[16]={0}, pcm[32];
    const int32_t *peak_ptr=peaks;
    memcpy(p+24,&peak_ptr,sizeof peak_ptr);
    for(unsigned i=0;i<32;i++) pcm[i]=i%2?-50000:100000;
    llfx_process(&s,p,pcm,16);
    assert(!s.moving && pcm[0]==199526 && pcm[1]==-99763);
    memset(pcm,0,sizeof pcm);
    peaks[3]=200000;
    llfx_process(&s,p,pcm,16);
    assert(s.moving);
    puts("PASS external carrier, dry mix and attack retrigger");
}
