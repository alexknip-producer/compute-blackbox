// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "multirate_delay.h"

static LlfxMultirateDelay line;

static float process(float input,float feedback)
{
    LlfxDelayTap tap=llfx_delay_read(&line);
    float out=tap.past+tap.direct*input;
    llfx_delay_write(&line,input+feedback*tap.past);
    return out;
}

static void start(unsigned frames)
{
    memset(&line,0,sizeof line);
    llfx_delay_time(&line,frames);
}

static void timing(unsigned frames)
{
    for (unsigned phase=0;phase<4;++phase) {
        start(frames);
        // Place the impulse after at least one full wrap of the PCM ring.
        unsigned pulse=49000+phase,peak_at=0;
        float peak=0;
        double sum=0,moment=0;
        for (unsigned i=0;i<pulse+frames+100;++i) {
            float y=process(i==pulse ? 1.f : i==0 ? 1.e-10f : 0.f,0);
            if (fabsf(y)>peak) { peak=fabsf(y); peak_at=i; }
            moment+=((int)i-(int)(pulse+frames))*y;
            sum+=y;
        }
        assert(peak_at==pulse+frames && fabs(sum-1)<.01 && fabs(moment/sum)<.1);
    }
}

static double tone_gain(unsigned frames,double hz)
{
    start(frames);
    double sum=0;
    for (unsigned i=0;i<frames+1000+4800;++i) {
        float y=process(.5f*sinf(i*(6.283185307179586*hz/48000)),0);
        if (i>=frames+1000) sum+=y*y;
    }
    return 10*log10(sum/(4800*.125)+1e-30);
}

static void interpolation_images(unsigned frames,unsigned rate)
{
    start(frames);
    const unsigned carrier=3011, length=48000;
    double real[4]={0},imag[4]={0};
    for (unsigned i=0;i<frames+500+length;++i) {
        double angle=6.283185307179586*i/48000;
        float y=process(.5f*(float)sin(angle*carrier),0);
        if (i<frames+500) continue;
        const unsigned bins[]={carrier,rate-carrier,rate+carrier,24000-carrier};
        for (unsigned k=0;k<4;++k) {
            if (bins[k]>24000) continue;
            real[k]+=y*cos(angle*bins[k]);
            imag[k]+=y*sin(angle*bins[k]);
        }
    }
    double reference=hypot(real[0],imag[0]);
    for (unsigned k=1;k<4;++k)
        assert(reference>1000 && hypot(real[k],imag[k])<reference*.001);
}

static void switch_rate(unsigned before,unsigned after)
{
    start(before);
    float previous=0;
    for (unsigned i=0;i<60000;++i) previous=process(.35f,.25f);
    llfx_delay_time(&line,after);
    for (unsigned i=0;i<after+2*MRD_FADE+200;++i) {
        float y=process(0,.95f);
        assert(fabsf(y-previous)<.003f);
        if (i>=MRD_FADE) assert(y==0);
        previous=y;
    }
}

static void warm_transition(void)
{
    start(12000);
    float previous=0, maximum_step=0;
    for (unsigned n=0;n<2000000;++n) previous=process(.02f,.95f);
    for (unsigned n=0;n<200000;++n) {
        // A sustained note has filled the line before the first edit.
        // Include consecutive edits during both types of crossfade.
        if (n==60000) llfx_delay_time(&line,12240);
        if (n==60120) llfx_delay_time(&line,14400);
        if (n==96000) llfx_delay_time(&line,18000);
        if (n==96120) llfx_delay_time(&line,28800);
        if (n==150000) llfx_delay_time(&line,9600);
        float y=process(.02f,.95f);
        if (n>59000 && fabsf(y-previous)>maximum_step) maximum_step=fabsf(y-previous);
        assert(isfinite(y) && fabsf(y)<.41f);
        previous=y;
    }
    printf("Live 95%% feedback edits: largest sample step %.6f FS\n",maximum_step);
    assert(maximum_step<.002f && previous>.02f);
}

int main(void)
{
    const unsigned times[]={0,1,12000,12001,16239,23999,24000,24001,31877,47999,48000};
    for (unsigned i=0;i<sizeof times/sizeof *times;++i) timing(times[i]);
    assert(llfx_delay_shift(12000,0)==0 && llfx_delay_shift(12001,0)==1);
    assert(llfx_delay_shift(11761,1)==1 && llfx_delay_shift(11760,1)==0);
    assert(llfx_delay_shift(24000,1)==1 && llfx_delay_shift(24001,1)==2);
    assert(llfx_delay_shift(23521,2)==2 && llfx_delay_shift(23520,2)==1);
    for (unsigned rate=0;rate<3;++rate) {
        unsigned frames=12000u<<rate;
        double pass=tone_gain(frames,1000), stop=tone_gain(frames,rate==1 ? 15000 : 7800);
        printf("%uk: 1 kHz %+.3f dB, %u Hz %+.2f dB\n",48>>rate,pass,rate==1 ? 15000 : 7800,stop);
        assert(fabs(pass)<.1 && (!rate || stop< -50));
        if (rate) {
            interpolation_images(frames,48000u>>rate);
            unsigned edge=rate==1 ? 14400 : 7200;
            for (unsigned hz=edge;hz<24000;hz+=137)
                assert(tone_gain(frames,hz)<-50);
        }
        start(frames);
        float peaks[5]={0};
        for (unsigned i=0;i<5*frames+200;++i) {
            float y=process(i==100 ? .5f : 0.f,.95f);
            if (i>=100+frames) {
                unsigned n=(i-100+frames/2)/frames;
                if (n<=5 && fabsf(y)>peaks[n-1]) peaks[n-1]=fabsf(y);
            }
        }
        for (unsigned i=1;i<5;++i) assert(peaks[i]>0 && peaks[i]<peaks[i-1]*.97f);
    }
    warm_transition();
    switch_rate(12000,18000);
    switch_rate(18000,36000);
    switch_rate(36000,1200);
    puts("PASS delay timing on four phases, wrap, DC, stopband, hysteresis, stale history and 95% decay");
}
