// SPDX-License-Identifier: GPL-3.0-or-later
// HARMONY from PITSCHMASCHINE, engine/px_dsp.c at 049b8bb. See README.md.
#include "../pitch-grains.h"
#include "../../ettorebox/math.h"
#include "yin.h"

// Byte offsets in the ABI 1.4 snapshot. GLIDE is the only 16-bit control.
enum { P_INTERVAL, P_LEVEL1, P_SCALE, P_KEY, P_VOICE2, P_GLIDE_LO, P_GLIDE_HI,
       P_TRACKING, P_DRY, P_LEVEL2 };
enum { FIXED, TRACK_FAST, TRACK_BASS, MUTED };
#define TRACK_WIDTH (1100.f * (48000.f/44100.f))
typedef struct { float target, step; unsigned remaining; } Glide;
typedef struct {
    History history;
    Grain voice[2];
    Glide glide[2];
    Yin yin;
    unsigned note, pending, misses, second_active, mode, config, glide_ms, ahead_fade;
    uint8_t scale[8];
    int steps[2], last_shift[2];
    float gain, period;
} Harmony;
_Static_assert(sizeof(Harmony)==18136, "manifest state size");

INLINE int fixed_semitones(unsigned i)
{
    if (i>=10) return (int)i+3; // b9 .. 2OCT
    unsigned distance=i>=5 ? i-5 : 4-i;
    int semi=3+distance+(distance>=3)+4*(distance==4);
    return i>=5 ? semi : -semi;
}

// Packed nibbles keep the donor's HARM_STEPS and modal roots in immediate
// operands; LLFX executable SRAM has no relocatable constant tables.
INLINE int scale_steps(unsigned i)
{
    if (i<5) return -(int)((0x22347u>>(4*i))&15);
    if (i<13) return (0x98874322u>>(4*(i-5)))&15;
    if (i<21) return (0xDDCCBAA9u>>(4*(i-13)))&15;
    return 14;
}

INLINE void set_scale(uint8_t *scale,unsigned mode)
{
    unsigned root=(0xB7542090u>>(4*(mode-1)))&15;
    unsigned major=0xAB5u; // C D E F G A B
    unsigned mask=mode==3 ? 0x9ADu : ((major | (major<<12))>>root);
    unsigned degree=0;
    for (unsigned pc=0;pc<12;++pc)
        if (mask & (1u<<pc)) scale[degree++]=pc;
    scale[7]=12;
}

INLINE void tune(Harmony *s,const uint8_t *p,unsigned voices,int attack)
{
    int pc=(s->note+12-p[P_KEY])%12, degree=0;
    while (s->scale[degree+1]<=pc) ++degree;
    if (s->scale[degree+1]-pc < pc-s->scale[degree]) ++degree;
    for (unsigned i=0;i<voices;++i) {
        int target=degree+s->steps[i]+7;
        int shift=s->scale[target%7]+(target/7-1)*12-pc;
        Glide *gl=s->glide+i;
        if (s->last_shift[i]!=shift) {
            gl->target=(1.f-exp2_control(shift*(1.f/12.f)))/TRACK_WIDTH;
            s->last_shift[i]=shift;
            gl->remaining=s->glide_ms*48;
            if (gl->remaining) gl->step=(gl->target-s->voice[i].inc)/gl->remaining;
        }
        if (!s->glide_ms || attack || (i==1 && !s->second_active)) {
            s->voice[i].inc=gl->target;
            gl->remaining=0;
        }
    }
    s->second_active=voices==2;
}

INLINE void observe(Harmony *s,const uint8_t *p,unsigned voices,float period)
{
    if (period==0.f) {
        s->pending=0;
        if (s->misses<3 && ++s->misses==3) s->note=0;
        return;
    }
    s->misses=0;
    float pitch=69.f+eb_logf((48000.f/440.f)/period)*17.31234f;
    unsigned note=(unsigned)(pitch+.5f), old=s->note;
    int bass=s->mode==TRACK_BASS;
    if (old && __builtin_fabsf(pitch-old)<(bass ? .73f : .62f)) note=old;
    if (bass && note!=old && s->pending!=note) { s->pending=note; return; }
    s->pending=0;
    s->period=period;
    s->note=note;
    if (note!=old) tune(s,p,voices,!old);
}

INLINE float alignment(float reference,float delay,float period)
{
    float d=reference-delay;
    float off=d-(int)(d/period)*period;
    if (off<0.f) off+=period;
    return off>(2048.f-1100.f-5.f)*(48000.f/44100.f) ? 0.f : off;
}

enum { AHEAD_FRAMES=384, AHEAD_FADE=64 };

INLINE float blend_heads(const History *h,unsigned w,float da,float db,float g)
{
    return pitch_read(h,w,da)*g+pitch_read(h,w,db)*(1.f-g);
}

INLINE float tracked_voice(Harmony *s,unsigned i,unsigned w)
{
    Grain *v=s->voice+i;
    Glide *gl=s->glide+i;
    if (gl->remaining) v->inc=--gl->remaining ? v->inc+gl->step : gl->target;
    float old=v->phase, a=wrap1(old+v->inc), b=wrap1(a+.5f);
    float da=3.f+a*TRACK_WIDTH, db=3.f+b*TRACK_WIDTH;
    if ((old<.5f)!=(a<.5f)) {
        if (__builtin_fabsf(old-a)>.5f) v->offset[0]=alignment(db+v->offset[1],da,s->period);
        else v->offset[1]=alignment(da+v->offset[0],db,s->period);
    }
    v->phase=a;
    float g=lfo_sin(a*.5f); g*=g;
    da+=v->offset[0]; db+=v->offset[1];
    if (s->ahead_fade==AHEAD_FADE) w-=AHEAD_FRAMES;
    float y=blend_heads(&s->history,w,da,db,g);
    if (s->ahead_fade && s->ahead_fade<AHEAD_FADE)
        y+=(blend_heads(&s->history,w-AHEAD_FRAMES,da,db,g)-y)*(s->ahead_fade*(1.f/AHEAD_FADE));
    return y;
}

INLINE void configure(Harmony *s,const uint8_t *p,unsigned voices)
{
    unsigned mode=p[P_SCALE] ? (p[P_TRACKING] ? TRACK_BASS : TRACK_FAST) : FIXED;
    if (mode!=s->mode) {
        yin_reset(&s->yin);
        s->gain=s->period=0.f;
        s->note=s->pending=s->misses=s->second_active=0;
        for (unsigned i=0;i<2;++i) {
            s->last_shift[i]=127;
            s->voice[i].offset[0]=s->voice[i].offset[1]=0.f;
            s->voice[i].step=s->voice[i].pending=s->glide[i].remaining=0;
        }
        s->mode=mode;
    }
    if (voices==1) s->second_active=0;
    s->glide_ms=p[P_GLIDE_LO]+256u*p[P_GLIDE_HI];
    if (mode) set_scale(s->scale,p[P_SCALE]);
    for (unsigned i=0;i<voices;++i) {
        unsigned interval=i ? p[P_VOICE2]-1u : p[P_INTERVAL];
        if (mode) {
            s->steps[i]=scale_steps(interval);
        } else {
            Grain *g=s->voice+i;
            int semi=fixed_semitones(interval);
            float width=(semi<0 ? 1400.f : 1100.f)*(48000.f/44100.f);
            float inc=(1.f-exp2_control(semi/12.f))/width;
            if (inc!=g->inc) g->pending=g->step=0;
            g->width=width; g->inc=inc;
        }
    }
    if (mode && s->note) tune(s,p,voices,0);
}

void llfx_process(void *state,const uint8_t *p,int32_t *pcm,unsigned frames)
{
    Harmony *s=state;
    unsigned voices=1+(p[P_VOICE2]!=0);
    float dry=p[P_DRY]*.01f;
    if (!p[P_LEVEL1] && (voices==1 || !p[P_LEVEL2])) {
        // Drop the note latch on mute. The next audible attack starts in tune.
        s->config=0;
        s->mode=MUTED;
        if (dry!=1.f)
            for (unsigned i=0;i<2*frames;++i) pcm[i]=pcm24(pcm[i]*dry);
        return;
    }
    unsigned glide=p[P_GLIDE_LO]+256u*p[P_GLIDE_HI];
    unsigned key=1u+p[P_INTERVAL]+(p[P_SCALE]<<5)+(p[P_KEY]<<9)+(p[P_VOICE2]<<13)
                 +((p[P_TRACKING]!=0)<<18)+(glide<<19);
    if (s->config!=key) { configure(s,p,voices); s->config=key; }
    float scale=voices==1 ? .011f : .0055f;
    float level1=p[P_LEVEL1]*scale, level2=p[P_LEVEL2]*scale;
    unsigned ahead=s->mode && p[P_TRACKING]==2 ? AHEAD_FADE : 0;
    History *h=&s->history;
    while (frames) {
        unsigned n=frames>RUN ? RUN : frames, w=h->write;
        for (unsigned i=0;i<n;++i) {
            unsigned pos=(w+i)&MASK;
            float x=llfx_mono(pcm+2*i)*(1.f/8388608.f);
            h->ring[pos]=x;
            if (pos<WINDOW) h->ring[RING+pos]=x;
        }
        float wet[2][RUN];
        if (!s->mode)
            for (unsigned v=0;v<voices;++v) voice_run(s->voice+v,h,wet[v],n,0,0,0,0);
        for (unsigned i=0;i<n;++i,pcm+=2) {
            unsigned pos=(w+i)&MASK;
            float x=h->ring[pos], sum=0.f;
            if (s->mode) {
                if (s->ahead_fade!=ahead) s->ahead_fade+=ahead ? 1 : -1;
                float period=yin_feed(&s->yin,x,s->mode==TRACK_BASS);
                if (period>=0.f) observe(s,p,voices,period);
                s->gain+=((s->note ? 1.f : 0.f)-s->gain)*.00735237f;
                if (s->gain>.0001f) {
                    float y=tracked_voice(s,0,pos)*level1;
                    if (voices==2) y+=tracked_voice(s,1,pos)*level2;
                    sum+=s->gain*y;
                } else if (!s->note) s->gain=0.f;
            } else {
                sum+=wet[0][i]*level1;
                if (voices==2) sum+=wet[1][i]*level2;
            }
            float voice_out=sum*8388608.f;
            pcm[0]=pcm24(dry*pcm[0]+voice_out);
            pcm[1]=pcm24(dry*pcm[1]+voice_out);
        }
        h->write=(w+n)&MASK; frames-=n;
    }
}
