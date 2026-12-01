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

int main(void)
{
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
