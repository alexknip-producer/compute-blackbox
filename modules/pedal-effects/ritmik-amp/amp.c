// SPDX-License-Identifier: GPL-3.0-only
// RITMIK AMP for the synchronous stereo LLFX ABI.
#include "llfx.h"
#define INLINE static inline __attribute__((always_inline))
#include "curve.h"
#include "tone.h"

_Static_assert(LLFX_SAMPLE_RATE == 48000, "filter tuning requires 48 kHz");
enum { CHANNEL, GAIN, BASS, MID, TREBLE, PRESENCE, VOLUME, LOW_CUT, STOMP, CONTROLS };
enum { CLEAN, BREAKUP, CRUNCH, LEAD };
typedef struct {
    ToneMemory tone;
    Adaa first;
    float input_lp, coupling_lp, plate_lp, presence_lp, sag, output_dc;
} Lane;
typedef struct {
    Stack stack;
    float drive, coupling, bandwidth, inter_gain, last_gain, bias;
    float presence_pole, presence_gain, mid_gain, makeup, power, sag_depth;
    float cut, level;
} Coeff;
typedef struct {
    Lane lane[2];
    Coeff k;
    Segment curve[8];
    uint8_t knob[CONTROLS];
    unsigned ready;
    float fade;
} Amp;
_Static_assert(sizeof(Amp)==324, "match module.json state_bytes");

INLINE void configure(Amp *s, unsigned tone_changed)
{
    const uint8_t *p=s->knob;
    // Stop the pi32 compiler lowering these profiles to external switch tables.
    volatile unsigned model=p[CHANNEL];
    Coeff *k=&s->k;
    float gain=p[GAIN]*.01f, bass=p[BASS]*.01f, mid=p[MID]*.01f, treble=p[TREBLE]*.01f;
    // Fullerton, Tweed, Citrus and Meridian voicings use the component
    // families of 0xFX. Drive is referred to normalized guitar input.
    if (model==CLEAN) {
        k->drive=.65f+3.3f*gain*gain; k->inter_gain=1.25f;
        k->coupling=.003f; k->bandwidth=.79f; k->bias=.06f;
        k->power=1.05f; k->sag_depth=.12f; k->makeup=5.f;
    } else if (model==BREAKUP) {
        k->drive=.9f+10.f*gain*gain; k->inter_gain=2.2f;
        k->coupling=.006f; k->bandwidth=.70f; k->bias=.22f;
        k->power=1.45f; k->sag_depth=.38f; k->makeup=2.4f;
    } else if (model==CRUNCH) {
        k->drive=1.7f+22.f*gain*gain; k->inter_gain=2.5f;
        k->coupling=.010f; k->bandwidth=.61f; k->bias=.16f;
        k->power=1.35f; k->sag_depth=.26f; k->makeup=2.1f;
    } else {
        k->drive=2.2f+44.f*gain*gain; k->inter_gain=3.1f;
        k->coupling=.021f; k->bandwidth=.72f; k->bias=.28f;
        k->power=1.25f; k->sag_depth=.15f; k->makeup=2.3f;
    }
    k->last_gain=model==CRUNCH ? 1.8f : 2.35f;
    k->presence_pole=model==CRUNCH || model==BREAKUP ? .436f : .473f;
    k->presence_gain=(p[PRESENCE]-50)*.018f;
    k->mid_gain=1.25f*((.5f+1.5f*mid)/(2.f-1.5f*mid)-1.f);
    if (p[STOMP]) {
        if (tone_changed) configure_bax(&k->stack.bax,bass,treble);
        k->makeup=1.f;
    } else if (tone_changed) configure_passive(&k->stack.passive,model,bass,mid,treble);
    float omega=p[LOW_CUT]*(6.2831853f/48000.f);
    k->cut=omega/(1.f+.5f*omega);
    k->level=p[VOLUME]*.01f;
    k->level *= k->level;
}

INLINE float lp(float x, float coeff, float *z)
{
    *z += coeff*(x-*z);
    return *z;
}

INLINE float tone(const Coeff *k, ToneMemory *s, float x, unsigned stomp)
{
    return stomp ? stomp_sample(&k->stack.bax,s,x,k->mid_gain) :
                      passive_sample(&k->stack.passive,s,x)*k->makeup;
}

INLINE float sample(Amp *s, Lane *ch, float x)
{
    const Coeff *k=&s->k;
    unsigned stomp=s->knob[STOMP], model=s->knob[CHANNEL];
    x -= lp(x,k->cut,&ch->input_lp);
    x=adaa(s->curve,&ch->first,x*k->drive);
    if (model==CLEAN) x=tone(k,&ch->tone,x,stomp);
    x -= lp(x,k->coupling,&ch->coupling_lp);
    x=lp(x,k->bandwidth,&ch->plate_lp);
    // Offset the grid operating point inside the curve's linear segment.
    x=shape(s->curve,x*k->inter_gain+k->bias)-.96f*k->bias;
    if (model>=CRUNCH) x=shape(s->curve,x*k->last_gain);
    if (model==LEAD) x=shape(s->curve,1.85f*x-.19f)+(.96f*.19f);
    if (model!=CLEAN) x=tone(k,&ch->tone,x,stomp);
    x += k->presence_gain*(x-lp(x,k->presence_pole,&ch->presence_lp));
    // Supply draw follows the pick attack; the reservoir recovers more
    // slowly. Keep the two independent stereo instances electrically isolated.
    float load=__builtin_fabsf(x);
    if (load>1.f) load=1.f;
    lp(load,load>ch->sag ? .0035f : .00030f,&ch->sag);
    x *= k->power*(1.f-k->sag_depth*ch->sag);
    if (x>1.f) x=1.f;
    if (x< -1.f) x=-1.f;
    x *= 1.5f-.5f*x*x;
    return x-lp(x,.00104f,&ch->output_dc);
}

INLINE void clear_lanes(Amp *s)
{
    // Zero just the histories, without an out-of-image memset call.
    volatile unsigned char *bytes=(volatile unsigned char *)s->lane;
    for (unsigned i=0; i<sizeof s->lane; ++i) bytes[i]=0;
}

void llfx_process(void *memory, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Amp *s=memory;
    if (!frames) return;
    unsigned changed=!s->ready;
    unsigned tone_changed=changed;
    if (changed) {
        init_curve(s->curve);
        for (unsigned i=0; i<CONTROLS; ++i) s->knob[i]=p[i];
        s->ready=1;
        s->fade=1.f;
    }
    // Both LLFX call sizes are multiples of eight. Control slew and switch
    // timing therefore follow the same sample clock at DMA8 and DMA16.
    while (frames) {
        unsigned run=frames<8 ? frames : 8;
        unsigned switching=s->knob[CHANNEL]!=p[CHANNEL] || s->knob[STOMP]!=p[STOMP];
        if (s->fade==0.f && switching) {
            clear_lanes(s);
            s->knob[CHANNEL]=p[CHANNEL];
            s->knob[STOMP]=p[STOMP];
            switching=0;
            tone_changed=changed=1;
        }
        for (unsigned i=GAIN; i<=LOW_CUT; ++i) {
            int diff=(int)p[i]-s->knob[i];
            if (diff) {
                int step=i==LOW_CUT ? 6 : 2;
                if (diff>step) diff=step;
                if (diff< -step) diff= -step;
                s->knob[i]+=diff;
                changed=1;
                if (i>=BASS && i<=TREBLE) tone_changed=1;
            }
        }
        if (changed) {
            configure(s,tone_changed);
            tone_changed=changed=0;
        }
        float step=switching ? -1.f/64.f : 1.f/64.f;
        frames-=run;
        for (; run; --run) {
            s->fade+=step;
            if (s->fade<0.f) s->fade=0.f;
            if (s->fade>1.f) s->fade=1.f;
            float level=s->fade*s->k.level*8388608.f;
            for (unsigned i=0; i<2; ++i, ++pcm) {
                float out=level*sample(s,&s->lane[i],*pcm*(1.f/8388608.f));
                if (out>8388607.f) out=8388607.f;
                if (out< -8388608.f) out=-8388608.f;
                *pcm=(int32_t)out;
            }
        }
    }
}
