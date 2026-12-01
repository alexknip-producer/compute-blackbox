// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../modules/pedal-effects/quadramaschine/quadramaschine.c"

static Quad state;
static uint8_t port[LLFX_SNAPSHOT32_PORT_BYTES];
static int32_t raw[32];

static void set(unsigned bit,unsigned width,unsigned value)
{
    uint8_t *p=port+LLFX_SNAPSHOT32_VALUES;
    for (unsigned i=0;i<width;++i,++bit) {
        unsigned mask=1u<<(bit%8);
        p[bit/8]=(p[bit/8]&~mask) | ((value>>i)&1u ? mask : 0);
    }
}

static void reset(void)
{
    memset(&state,0,sizeof state);
    memset(port,0,sizeof port);
    port[LLFX_BPM]=120;
    const int32_t *input=raw;
    memcpy(port+LLFX_SNAPSHOT32_RAW,&input,sizeof input);
    for (unsigned v=0;v<VOICES;++v) {
        unsigned b=FIRST_VOICE+v*VOICE_BITS;
        set(b+PITCH,6,24);
        set(b+DEGREE,5,14);
        set(b+DETUNE,7,50);
        set(b+PAN,8,100);
    }
}

static void check_shift(int poly)
{
    reset();
    set(ALGO,1,poly);
    set(FIRST_VOICE+VOL,6,61);
    set(FIRST_VOICE+PITCH,6,31);
    const float tones[2]={173.f,463.f};
    float shifted[2]={0}, unshifted[2]={0}, shifted_q[2]={0}, unshifted_q[2]={0};
    for (unsigned n=0;n<48000;n+=16) {
        int32_t pcm[32];
        for (unsigned i=0;i<16;++i) {
            float t=(n+i)*(6.283185307f/48000.f);
            float x=sinf(tones[0]*t);
            if (poly) x+=sinf(tones[1]*t);
            pcm[2*i]=pcm[2*i+1]=(int32_t)(500000.f*x);
        }
        llfx_process(&state,port,pcm,16);
        if (n<12000) continue;
        for (unsigned i=0;i<16;++i) {
            float t=(n+i)*(6.283185307f/48000.f);
            for (unsigned k=0;k<(poly ? 2u : 1u);++k) {
                shifted[k]+=pcm[2*i]*sinf(1.498307077f*tones[k]*t);
                shifted_q[k]+=pcm[2*i]*cosf(1.498307077f*tones[k]*t);
                unshifted_q[k]+=pcm[2*i]*cosf(tones[k]*t);
                unshifted[k]+=pcm[2*i]*sinf(tones[k]*t);
            }
        }
    }
    for (unsigned k=0;k<(poly ? 2u : 1u);++k)
        assert(hypotf(shifted[k],shifted_q[k])>4.f*hypotf(unshifted[k],unshifted_q[k]));
}

int main(void)
{
    check_shift(0);
    check_shift(1);
    int32_t pcm[32];
    reset();
    set(DRY,6,61);
    for (unsigned i=0;i<32;++i) pcm[i]=(int32_t)i*12933-12344;
    llfx_process(&state,port,pcm,16);
    for (unsigned i=0;i<32;++i) assert(pcm[i]==(int32_t)i*12933-12344);

    reset();
    set(FIRST_VOICE+VOL,6,61);
    set(FIRST_VOICE+PAN,8,0);
    set(FIRST_VOICE+TIME_MS,7,1);
    set(FIRST_VOICE+FB,7,50);
    set(LOOP_MS,7,1);
    set(LOOP_FB,7,50);
    float echoes[3]={0};
    for (unsigned n=0;n<480;n+=16) {
        memset(pcm,0,sizeof pcm);
        if (n==0) pcm[0]=pcm[1]=1000000;
        llfx_process(&state,port,pcm,16);
        if (n==0) assert(!pcm[0] && !pcm[1]);
        if (n==96) { assert(pcm[0]>0 && !pcm[1]); echoes[0]=pcm[0]; }
        if (n==192) { assert(pcm[0]==pcm[1] && pcm[1]>0); echoes[1]=pcm[0]; assert(pcm[2]>0 && !pcm[3]); }
        if (n==288) echoes[2]=pcm[0];
    }
    assert(echoes[0]>0 && echoes[1]>0 && echoes[2]>0);

    reset();
    set(TRACK,1,1);
    set(MODE,1,1);
    set(SCALE,4,0);
    set(FIRST_VOICE+VOL,6,49);
    set(FIRST_VOICE+DEGREE,5,16);
    for (unsigned n=0;n<24000;n+=8) {
        for (unsigned i=0;i<8;++i) {
            // Bass E1 fed through RAW INPUT. E in C major harmonizes to G.
            raw[2*i]=raw[2*i+1]=(int32_t)(1000000.f*sinf((n+i)*.00539371f));
            pcm[2*i]=pcm[2*i+1]=0;
        }
        llfx_process(&state,port,pcm,8);
        for (unsigned i=0;i<16;++i) assert(!pcm[i]); // RAW never leaks into wet.
    }
    assert(state.note==28 && degree_shift(&state,2)==3);
    assert(fabsf(state.voice[0].ratio-exp2f(3.f/12.f))<.001f);
    set(TRACK,1,0);
    llfx_process(&state,port,pcm,8);
    assert(!state.tracking && !state.diatonic && state.note==0);

    const uint8_t *p=llfx_parameter_data(port);
    set(SYNC,1,1);
    assert(time_frames(p,0,10,24000)==16000);
    assert(time_frames(p,0,11,24000)==24000);
    assert(time_frames(p,0,12,24000)==36000);
    assert(time_frames(p,0,16,96000)==384000);
    // Keep the 1/1 tap valid at minimum BPM and across the common ring wrap.
    reset();
    DelayLine *d=&state.loop;
    for (unsigned i=0;i<384064;++i)
        delay_store(d,(CLOCK_WRAP-384000+i)%CLOCK_WRAP, i<128 ? .5f : 0.f);
    assert(delay_read(d,63,384000,0.f)>.4f);
    puts("PASS QUADRAMASCHINE dry stereo, PAN, both feedback loops, RAW bass tracking, diatonic pitch and synced delay");
}
