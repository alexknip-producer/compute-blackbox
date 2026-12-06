// SPDX-License-Identifier: GPL-3.0-only
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../modules/pedal-effects/stimmaschine/stimmaschine.c"

static void render(unsigned depth,float amp,int decay,double *rms,int *tail,int invert)
{
    Stimm s={0};
    uint8_t p[LLFX_PROCESS_BYTES]={2,0,0,50,12,68,0,2,50,100,depth,24,68};
    double accum=0;
    *tail=0;
    for (unsigned n=0;n<9600;n+=8) {
        int32_t pcm[16];
        for(unsigned i=0;i<8;i++){
            unsigned frame=n+i;
            float x=amp*sinf(frame*.0654498469f);
            if(decay) x*=expf(-(int)frame*.001f);
            pcm[2*i]=pcm[2*i+1]=(invert?-1:1)*(int32_t)x;
        }
        llfx_process(&s,p,pcm,8);
        for(unsigned i=0;i<8;i++){
            if(n>=2400)accum+=(double)pcm[2*i]*pcm[2*i];
            if(n>=9400 && pcm[2*i]) ++*tail;
        }
    }
    *rms=sqrt(accum/7200);
}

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
    uint8_t p[LLFX_PROCESS_BYTES]={2,0,TALK_AUTO,100,12,68,0,2,50,100,0,24,2};
    int32_t peaks[8]={2000000};
    const int32_t *peak_ptr=peaks;
    memcpy(p+24,&peak_ptr,sizeof peak_ptr);
    p[LLFX_BPM]=120; // Quarter note, two full cycles per second.
    float from=264.f+38.4f*(locus(p[0])&31);
    float to=264.f+38.4f*(locus(p[1])&31);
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
    assert(s.hz[0]==264.f+38.4f*(s.grid_a&31));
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

static void auto_random(unsigned a, unsigned b)
{
    Stimm s={0};
    uint8_t p[LLFX_PROCESS_BYTES]={a,b,TALK_AUTO,50,12,68,0,2,50,100,0,24,118};
    control_tick(&s,p);
    unsigned changed_a=0, changed_b=0;
    for (unsigned i=0; i<2000; ++i) {
        float phase=s.auto_phase;
        unsigned grid_a=s.grid_a, grid_b=s.grid_b;
        uint32_t expected=s.rng;
        float expected_hz=264.f+38.4f*blend(grid_a&31,grid_b&31,
                                           1.f-2.f*fabsf(phase-.5f));
        control_tick(&s,p);
        int turn_at_a=s.auto_phase<phase;
        int turn_at_b=phase<.5f && s.auto_phase>=.5f;
        if ((turn_at_a && b==RANDOM_PHONE) || (turn_at_b && a==RANDOM_PHONE))
            draw(&expected);
        assert(s.rng==expected);
        assert((turn_at_a && b==RANDOM_PHONE) || s.grid_b==grid_b);
        assert((turn_at_b && a==RANDOM_PHONE) || s.grid_a==grid_a);
        assert(fabsf(s.hz[0]-expected_hz)<.001f);
        changed_a+=s.grid_a!=grid_a;
        changed_b+=s.grid_b!=grid_b;
    }
    assert((a==RANDOM_PHONE) ? changed_a>10 : changed_a==0);
    assert((b==RANDOM_PHONE) ? changed_b>10 : changed_b==0);
}

int main(void)
{
    auto_talk();
    auto_random(RANDOM_PHONE,0);
    auto_random(2,RANDOM_PHONE);
    auto_random(RANDOM_PHONE,RANDOM_PHONE);
    puts("PASS AUTO TALK redraws only the upcoming random endpoint at each turn");
    Stimm s={0};
    uint8_t p[LLFX_PROCESS_BYTES]={2,0,27,50,12,68,0,2,50,0,0,24,68};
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
    memset(&s,0,sizeof s);
    p[2]=0;p[0]=14;
    llfx_process(&s,p,pcm,16);
    assert(!s.armed && s.cooldown>0);

    double baseline=0, previous=0, max_jump=0, max_gain=0;
    for(unsigned d=0;d<=100;d++){
        double positive,negative,noise,decay;
        int tail;
        render(d,1700000,0,&positive,&tail,0);
        render(d,1700000,0,&negative,&tail,1);
        assert(fabs(positive-negative)<1.);
        if(!d)baseline=positive;
        max_gain=fmax(max_gain,positive/baseline);
        if(d && positive>previous) max_jump=fmax(max_jump,20*log10(positive/previous));
        previous=positive;
        render(d,35,0,&noise,&tail,0);
        render(d,2000000,1,&decay,&tail,0);
        if(d>=80)assert(noise==0. && tail==0);
    }
    printf("max gain=%g max jump=%g\n",max_gain,max_jump);
    assert(max_gain<1.01 && max_jump<1.);
    printf("PASS Raw Input and +6 dB, symmetric DSP, silent high-Degrade noise and tails, max upward step %.3f dB\n",max_jump);
}
