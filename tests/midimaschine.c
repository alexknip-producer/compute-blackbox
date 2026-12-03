// SPDX-License-Identifier: GPL-3.0-only
// Feed physical PCM through the packed ABI and exercise the production
// foreground voice reconciler, including partial transport sends.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../modules/pedal-effects/midimaschine/midimaschine.c"
typedef struct { LlfxMidiVoice desired, sent[2]; unsigned release; } MidiVoiceState;
static MidiVoiceState midi_voices[1];
static unsigned midi_voice_pending, midi_voice_connected=3, midi_now;
static unsigned midi_echo_next[2];
static struct { unsigned fingerprint,at; } midi_echo[2][8];
static unsigned midi_fingerprint(const LlfxMidiEvent *e) { return e->bytes[0]; }
#define fm1_irq_off() ((void)0)
#define fm1_irq_on() ((void)0)
typedef struct { unsigned port,status,a,b,frame; } Message;
static Message events[2048];
static unsigned count,t,blocked;
static int capture(unsigned port,const uint8_t *b,unsigned n)
{
    assert(n==3 && b[1]<128 && b[2]<128);
    if (blocked&(1u<<port)) return 0;
    assert(count<2048);
    events[count++]=(Message){port,b[0],b[1],b[2],t};
    return 1;
}
static int usb(const uint8_t *b,unsigned n){ return capture(0,b,n); }
static int bt(const uint8_t *b,unsigned n){ return capture(1,b,n); }
static struct { int (*send)(const uint8_t *,unsigned); } midi_transport[2]={{usb},{bt}};
#include "../firmware/core/midi_voice.h"

static Tracker tracker;
static LlfxMidiBlock block;
static uint8_t p[LLFX_MIDI_PORT_BYTES];
static unsigned dma;
static double phase;
static void init(unsigned frames)
{
    tracker=(Tracker){0}; block=(LlfxMidiBlock){0}; midi_voices[0]=(MidiVoiceState){0};
    midi_voices[0].sent[0].bend=midi_voices[0].sent[1].bend=8192;
    t=count=blocked=midi_voice_pending=0; midi_voice_connected=3; dma=frames; phase=0;
    memset(p,0,sizeof p); p[RESPONSE]=1; p[SENSITIVITY]=50; p[VELOCITY]=1;
    p[CHANNEL]=1; p[DRY]=100; p[PEDAL_HOLD]=1; p[TRANSPOSE]=TRANSPOSE_ZERO;
    LlfxMidiBlock *m=&block; memcpy(p+LLFX_SNAPSHOT32_PORT_BYTES,&m,sizeof m);
}
static void play(float hz,float amplitude,unsigned frames)
{
    while (frames) {
        unsigned n=frames<dma ? frames : dma;
        int32_t raw[256], audio[256];
        for (unsigned i=0;i<n;++i) {
            phase+=hz*6.283185307179586/48000;
            float x=amplitude*(.7*sin(phase)+.23*sin(2*phase)+.07*sin(3*phase));
            raw[2*i]=raw[2*i+1]=(int32_t)(x*8388607)&0xffffff;
            audio[2*i]=654321; audio[2*i+1]=-654321;
        }
        const int32_t *r=raw; memcpy(p+LLFX_RAW_INPUT_OFFSET,&r,sizeof r);
        block.connected=midi_voice_connected; block.frames=n; block.frame=t;
        block.delivered[0]=midi_voices[0].sent[0]; block.delivered[1]=midi_voices[0].sent[1];
        llfx_process(&tracker,p,audio,n);
        block.voice_reset=0;
        for (unsigned i=0;i<n;++i) {
            assert(abs(audio[2*i]-(int)(654321*p[DRY]/100))<=1);
            assert(abs(audio[2*i+1]+(int)(654321*p[DRY]/100))<=1);
        }
        midi_voices[0].desired=block.desired; midi_voice_pending=1;
        t+=n; midi_voice_service(); frames-=n;
    }
}
static unsigned ons(unsigned port,int key)
{
    unsigned total=0;
    for (unsigned i=0;i<count;++i) if (events[i].port==port && events[i].status>>4==9 &&
        (key<0 || events[i].a==(unsigned)key)) ++total;
    return total;
}
static void balanced_events(void)
{
    int key[2]={-1,-1};
    for (unsigned i=0;i<count;++i) {
        Message e=events[i];
        if (e.status>>4==9) { assert(key[e.port]<0); key[e.port]=16*e.a+(e.status&15); }
        if (e.status>>4==8) { assert(key[e.port]==(int)(16*e.a+(e.status&15))); key[e.port]=-1; }
        assert(e.status>>4!=11);
    }
    assert(key[0]==-1 && key[1]==-1);
}
static void hold(unsigned latch)
{
    init(8); p[OUTPUT]=2; p[LATCH]=latch; p[BEND]=1;
    play(220,.3,7200); assert(ons(0,57)==1 && ons(1,57)==1);
    p[LLFX_FOOT_HELD]=1;
    if (latch) {
        play(220,.3,14392); assert(!tracker.held);
        p[LLFX_FOOT_HELD]=0; play(220,.3,8); p[LLFX_FOOT_HELD]=1;
        play(220,.3,14392); assert(!tracker.held);
    }
    play(220,.3,8); assert(tracker.held);
    unsigned frozen=count;
    play(330,.22,18000);
    assert(tracker.held && count==frozen && tracker.note.recognized==64);
    p[LLFX_FOOT_HELD]=0; play(330,.22,8);
    if (latch) {
        assert(tracker.held && count==frozen);
        p[LLFX_FOOT_HELD]=1; play(330,.22,14400);
    }
    assert(!tracker.held && ons(0,64)==1 && ons(1,64)==1);
    p[LLFX_FOOT_HELD]=0; play(0,0,4800); balanced_events();
    p[LLFX_FOOT_HELD]=1; play(0,0,16000); assert(!tracker.held);
}
static void transpose(void)
{
    init(8); p[OUTPUT]=2; p[BEND]=2; p[TRANSPOSE]=48;
    play(220,.3,7200);
    assert(tracker.note.recognized==57 && ons(0,81)==1 && ons(1,81)==1);
    play(233.08,.3,7200);
    unsigned bend=tracker.target.bend;
    assert(bend>8192 && ons(0,81)==1);
    p[TRANSPOSE]=47;
    play(233.08,.3,8);
    assert(ons(0,81)==2 && abs((int)tracker.target.bend-(int)bend)<1000);
    p[LLFX_FOOT_HELD]=1;
    play(233.08,.3,8);
    assert(tracker.held);
    unsigned frozen=count;
    p[TRANSPOSE]=0;
    play(233.08,.3,7200);
    assert(count==frozen);
    p[LLFX_FOOT_HELD]=0;
    play(233.08,.3,8);
    assert(!tracker.held && ons(0,34)==1 && ons(1,34)==1);
    play(0,0,4800); balanced_events();

    init(8); p[INSTRUMENT]=1;
    play(30.8677,.3,12000); assert(ons(0,23)==1);
    p[TRANSPOSE]=0;
    play(30.8677,.3,8); balanced_events();
    p[TRANSPOSE]=1;
    play(30.8677,.3,8); assert(ons(0,0)==1);
    play(0,0,4800); balanced_events();
}

static void recorded_pcm(int bass)
{
    init(8);
    p[INSTRUMENT]=bass;
    int16_t input[8];
    LlfxMidiVoice previous={0};
    while (fread(input,sizeof *input,8,stdin)==8) {
        int32_t pcm[16];
        for (unsigned j=0;j<8;++j) pcm[2*j]=pcm[2*j+1]=input[j]*256;
        llfx_process(&tracker,p,pcm,8);
        t+=8;
        LlfxMidiVoice v=block.desired;
        if (v.velocity && (!previous.velocity || previous.strike!=v.strike || previous.note!=v.note))
            printf("%u %u\n",t,v.note);
        previous=block.delivered[0]=v;
    }
}

int main(int argc,char **argv)
{
    if (argc==3 && !strcmp(argv[1],"--pcm")) {
        recorded_pcm(atoi(argv[2]));
        return 0;
    }
    for (unsigned d=8;d<=128;d*=2) {
        init(d); p[INSTRUMENT]=1; p[DRY]=0; p[VELOCITY]=0;
        play(30.8677,.3,12000); assert(ons(0,23)==1 && events[0].b==100);
        printf("DMA%u B0 first Note On %.2f ms\n",d,events[0].frame/48.);
        play(0,0,4800); balanced_events();
    }
    init(16); p[INSTRUMENT]=1; play(27.5,.4,12000); assert(ons(0,21)==1);
    hold(0); hold(1); transpose();
    init(8); play(220,.28,7200); play(277.18,.28,7200);
    assert(ons(0,57)==1 && ons(0,61)==1);
    play(277.18,.028,4000); play(277.18,.48,7200); assert(ons(0,61)==2);
    play(0,0,3000); balanced_events();
    init(8); p[BEND]=2; p[OUTPUT]=2; play(220,.25,4800);
    blocked=2; play(246.94,.25,4800);
    assert(ons(0,-1)==1 && midi_voices[0].sent[0].bend>8192);
    p[CHANNEL]=12; play(329.63,.25,4800); assert(ons(0,-1)>=2 && ons(1,-1)==1);
    blocked=0; play(329.63,.25,16); assert(midi_voices[0].sent[1].channel==11);
    p[OUTPUT]=0; play(329.63,.25,16); assert(!midi_voices[0].sent[1].velocity);
    play(0,0,4000); balanced_events();
    init(8); play(220,.2,6000); p[LLFX_FOOT_HELD]=1; play(0,0,4800);
    assert(tracker.held); p[LLFX_FOOT_HELD]=0; play(0,0,8); balanced_events();
    unsigned previous=count; play(80,.9,28); play(0,0,4800); assert(count==previous);
    puts("PASS raw input, dry, bass range, articulation, bend, routing and HOLD");
}
