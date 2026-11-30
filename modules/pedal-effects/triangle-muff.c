// SPDX-License-Identifier: GPL-3.0-only
// Independent reduced-circuit model of Aion FX's "Triangle Standard" values.
// Capacitor states and signal amplitudes inside the model are in volts.
#include "dsp.h"

typedef struct {
    float feedback, diode_cap;
} ClipStage;
typedef struct {
    float previous, input_dc, preamp, sustain_dc, interstage_dc;
    ClipStage first, second;
    float low, high_cap, output_dc;
} Channel;
typedef struct {
    float drive, coupling, tone, volume;
} Knobs;
typedef struct {
    Channel channel[2];
    Knobs knobs, target, step;
    unsigned key, remaining, stereo;
} Triangle;
_Static_assert(sizeof(Triangle) == 156, "manifest state size");

#define CORE_RATE (2.f * LLFX_SAMPLE_RATE)
#define FEEDBACK (1.f / 470000.f)
#define BIAS (1.f / 100000.f)
#define CAP_G (500e-12f * CORE_RATE)

// Linearized common-emitter stage. With open-loop gain A, the base voltage
// is u/(1+A), where u is the voltage across the collector-to-base feedback.
INLINE float linear_feedback(float input, float previous, float rin, float a)
{
    float conductance = FEEDBACK + (1.f/rin + BIAS)/(1.f+a);
    return (input/rin + CAP_G*previous) * (1.f/(conductance+CAP_G));
}

INLINE float clip_stage(ClipStage *s, float x, float collector)
{
    // 100 ohm emitter resistor plus nominal 35 ohm intrinsic emitter resistance.
    float a = collector / 135.f;
    float open = linear_feedback(x, s->feedback, 8200.f, a);
    float rth = 1.f/(FEEDBACK + (1.f/8200.f + BIAS)/(1.f+a) + CAP_G);
    float rcap = 1.f/(100e-9f*CORE_RATE);
    float diode = open - s->diode_cap;
    float magnitude = __builtin_fabsf(diode);
    // Closed-form backward-Euler solution for the 100 nF series capacitor
    // and antiparallel silicon pair. The two conducting slopes meet at 0.58 V.
    float knee_current = (.58f-.45f)/2200.f;
    float knee = .58f + (rth+rcap)*knee_current;
    float current = 0.f;
    if (magnitude > knee)
        current = knee_current + (magnitude-knee)*(1.f/(rth+rcap+130.f));
    else if (magnitude > .45f)
        current = (magnitude-.45f)*(1.f/(rth+rcap+2200.f));
    if (diode < 0.f) current = -current;
    s->diode_cap += rcap*current;
    s->feedback = open-rth*current;
    return (-a/(1.f+a))*s->feedback;
}

INLINE float ac_couple(float *dc, float x, float k)
{
    *dc += k*(x-*dc);
    return x-*dc;
}

INLINE float core(Channel *c, const Knobs *k, float x)
{
    const float a = 10000.f/135.f;
    const float pre_input = 33000.f + 1.f/(BIAS+(1.f+a)*FEEDBACK);
    x = ac_couple(&c->input_dc, x, 1.f/(1.f+CORE_RATE*100e-9f*pre_input));
    float u = linear_feedback(x, c->preamp, 33000.f, a);
    // Headroom of the 9 V input stage. Feed the limited voltage back into C2.
    c->preamp = u < -2.8f ? -2.8f : u > 2.8f ? 2.8f : u;
    x = ac_couple(&c->sustain_dc, (-a/(1.f+a))*c->preamp, k->coupling);
    x = clip_stage(&c->first, x*k->drive, 10000.f);
    const float inter_input = 8200.f + 1.f/(BIAS+(1.f+15000.f/135.f)*FEEDBACK);
    x = ac_couple(&c->interstage_dc, x, 1.f/(1.f+CORE_RATE*100e-9f*inter_input));
    return clip_stage(&c->second, x, 15000.f);
}

INLINE float tone_stack(Channel *s, float x, float tone)
{
    // Solve the two RC nodes together. The 100k pot loads both branches even
    // at its endpoints. hi is the voltage across the series 4 nF capacitor.
    const float r = 1.f/33000, p = 1.f/100000;
    const float lp = 1.f/(2*LLFX_SAMPLE_RATE*10e-9f);
    const float hp = 1.f/(2*LLFX_SAMPLE_RATE*4e-9f);
    const float a = 1.f+lp*(r+p), b = lp*p, c = hp*p, d = 1.f+hp*(r+p);
    const float inv = 1.f/(a*d-b*c);
    float low = (d*inv)*s->low - (b*inv)*s->high_cap + ((d*lp-b*hp)*(r+p)*inv)*x;
    float hi = (a*inv)*s->high_cap - (c*inv)*s->low + ((a*hp-c*lp)*(r+p)*inv)*x;
    s->low = 2.f*low-s->low;
    s->high_cap = 2.f*hi-s->high_cap;
    return low + tone*((x-hi)-low);
}

INLINE void settle(Triangle *s)
{
    s->knobs.drive = s->target.drive;
    s->knobs.coupling = s->target.coupling;
    s->knobs.tone = s->target.tone;
    s->knobs.volume = s->target.volume;
}

INLINE void set_knobs(Triangle *s, const uint8_t *p)
{
    unsigned key = 1u+p[0]+((unsigned)p[2]<<8)+((unsigned)p[4]<<16);
    if (s->key == key) return;
    float bottom = 820.f + 100000.f*(p[0]*.01f);
    float tap = bottom/100820.f;
    float pot_source = bottom*(1.f-tap);
    const float next_input = 8200.f + 1.f/(BIAS+(1.f+10000.f/135.f)*FEEDBACK);
    s->target.drive = tap*next_input/(next_input+pot_source);
    s->target.coupling = 1.f/(1.f+CORE_RATE*100e-9f*(next_input+pot_source));
    s->target.tone = p[2]*.01f;
    float v = p[4]*.01f;
    s->target.volume = v*v*v; // Approximate 100k audio-taper output pot.
    if (!s->key) {
        settle(s);
    } else {
        s->remaining = 128;
        s->step.drive = (s->target.drive-s->knobs.drive)/128.f;
        s->step.coupling = (s->target.coupling-s->knobs.coupling)/128.f;
        s->step.tone = (s->target.tone-s->knobs.tone)/128.f;
        s->step.volume = (s->target.volume-s->knobs.volume)/128.f;
    }
    s->key = key;
}

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Triangle *s = state;
    set_knobs(s, p);
    for (unsigned i = 0; i < frames; ++i) {
        if (s->remaining) {
            s->knobs.drive += s->step.drive;
            s->knobs.coupling += s->step.coupling;
            s->knobs.tone += s->step.tone;
            s->knobs.volume += s->step.volume;
            if (!--s->remaining) settle(s);
        }
        // A mono input shares one circuit until the channels first diverge.
        // Copy the complete capacitor history before consuming that frame.
        if (!s->stereo && pcm[0] != pcm[1]) {
            const unsigned char *src = (const unsigned char *)&s->channel[0];
            unsigned char *dst = (unsigned char *)&s->channel[1];
            for (unsigned j = 0; j < sizeof(Channel); ++j) dst[j] = src[j];
            s->stereo = 1;
        }
        for (unsigned ch = 0; ch <= s->stereo; ++ch) {
            Channel *c = &s->channel[ch];
            float x = pcm[ch]*(2.5f/8388608.f);  // Nominal ADC peak in volts.
            float mid = core(c, &s->knobs, .5f*(x+c->previous));
            float end = core(c, &s->knobs, x);
            c->previous = x;
            float wet = tone_stack(c, .5f*(mid+end), s->knobs.tone);
            // AC-coupled, inverting 12k / 2.7k recovery stage.
            wet = ac_couple(&c->output_dc, wet, 1.f/(1.f+48000.f*100e-9f*80000.f));
            pcm[ch] = pcm24(wet*s->knobs.volume*(-12000.f/2700.f)*(8388608.f/2.5f));
        }
        if (!s->stereo) pcm[1] = pcm[0];
        pcm += 2;
    }
}
