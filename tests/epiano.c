// SPDX-License-Identifier: GPL-3.0-only
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../modules/ettorebox/epiano.c"

static void play(px_engine *s,px_engine *t,const uint8_t *p,unsigned frames,int chord,int silence) {
    for(unsigned at=0;at<frames;at+=16) {
        int32_t x[32],y[32];
        for(unsigned j=0;j<16;j++) {
            float a=(float)(at+j)/48000.f;
            float env=a<.003f?a/.003f:expf(-a*.7f);
            float z=silence?0.f:.22f*env*(sinf(6.2831853f*110.f*a)+.3f*sinf(6.2831853f*220.f*a));
            if(chord&&!silence)z+=.18f*env*(sinf(6.2831853f*164.813778f*a)+.3f*sinf(6.2831853f*329.627556f*a));
            x[2*j]=x[2*j+1]=(int32_t)(z*8388608.f);
        }
        memcpy(y,x,sizeof x);
        llfx_process(s,p,x,16);llfx_process(t,p,y,8);llfx_process(t,p,y+16,8);
        assert(!memcmp(x,y,sizeof x));
        for(unsigned j=0;j<32;j++)assert(x[j]>=-LLFX_BUS_FS&&x[j]<LLFX_BUS_FS);
    }
    assert(!memcmp(s,t,sizeof *s));
}
int main(void) {
    px_engine s={0},t={0};
    uint8_t p[16]={50,50,50,50,0};
    int32_t zero[16]={0};
    for(unsigned i=0;i<512;i++){llfx_process(&s,p,zero,8);for(unsigned j=0;j<16;j++)assert(zero[j]==0);}
    assert(!s.strikes);
    memset(&s,0,sizeof s);
    play(&s,&t,p,24000,0,0);
    printf("EPIANO mono: %u strikes, note A2=%d\n",s.strikes,s.vo[9]);
    assert(s.strikes>0 && s.vo[9]>=0);
    assert(s.strikes<=6);
    memset(&s,0,sizeof s);memset(&t,0,sizeof t);
    play(&s,&t,p,24000,1,0);
    printf("EPIANO chord: %u strikes, A2=%d, E3=%d\n",s.strikes,s.vo[9],s.vo[16]);
    assert(s.vo[9]>=0&&s.vo[16]>=0);
    play(&s,&t,p,96000,0,1);
    assert(s.vo[9]<0&&s.vo[16]<0);
    memset(&s,0,sizeof s);p[4]=100;
    int32_t raw[16];
    for(unsigned j=0;j<16;j++)raw[j]=(int32_t)j*1000-5000;
    int32_t copy[16];memcpy(copy,raw,sizeof raw);
    llfx_process(&s,p,raw,8);assert(!memcmp(raw,copy,sizeof raw));
    puts("EPIANO: silence, note, chord, release, exact DMA8/16 and dry pass OK");
}
