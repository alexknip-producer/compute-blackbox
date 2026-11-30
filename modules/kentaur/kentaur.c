// SPDX-License-Identifier: BSD-3-Clause
// Circuit adapted from ChowCentaur Traditional / TeensyCentaur.
// Copyright (c) 2020, jatinchowdhury18. See LICENSES/ChowCentaur-BSD.txt.
#include "llfx.h"


// kOhm, microfarad, volt and milliampere. Trapezoidal capacitor companion
// voltage e has series resistance RC(c). After a solve, e += 2*RC(c)*current.
#define RC(c) (500.0f / (LLFX_SAMPLE_RATE * (c)))
#define INLINE static inline __attribute__((always_inline))

typedef struct {
    float input, c3, c5, c16, amp_current, feedback;
    float c4, c6, c11, c12, c9, c10, sum, tone, output;
} Channel;

typedef struct {
    float pre_g, pre_r, pot_a, amp_hi, amp_lo, amp_lp;
    float feed_g, wiper_r, link_g, junction_r, clip_g, diode_r;
    float port_scale, diode_slope, tone_hi, tone_lp, out_lp, volume, dry_volume;
} Coeff;

typedef struct {
    Channel channel;
    Coeff coeff;
    float gain, treble, level, mix;
    unsigned ready;
    uint32_t controls;
    float target_gain, target_treble, target_level, target_mix;
} Kentaur;
_Static_assert(sizeof(Kentaur) == 176, "update declared LLFX state size");

INLINE float parallel(float a, float b) { return a*b/(a+b); }

// A trapezoidal one-pole. Memory is the integrator voltage.
INLINE float lowpass(float x, float g, float *memory)
{
    float delta = g * (x - *memory);
    float y = *memory + delta;
    *memory = y + delta;
    return y;
}

INLINE void configure(Coeff *k, float gain, float treble)
{
    const float r5 = parallel(5.1f, RC(.068f));
    const float feed_r = 1.f / (1.f/r5 + 1.f/1.5f + 1.f/(1.f+RC(.39f)));
    k->pot_a = 100.f * gain;
    float bottom = 100.f * (1.f-gain);
    k->pre_g = 1.f/(parallel(10.f, RC(.068f)) + k->pot_a);
    k->pre_r = 1.f/(1.f/RC(.1f) + k->pre_g + 1.f/(1.5f+parallel(15.f,RC(1.f))));

    // Non-inverting op amp: 1 + (R12 || C8) / (R10b + (R11 || C7)).
    float rb = bottom + 2.f;
    k->amp_hi = 1.f/rb;
    k->amp_lo = 1.f/(rb+15.f);
    k->amp_lp = RC(.082f)/(RC(.082f)+parallel(rb,15.f));

    // Collapse the linear FF2 network towards the C10/R16 junction.
    // This form also handles a wiper at either end without an epsilon resistor.
    k->feed_g = 1.f/(feed_r+k->pot_a);
    k->wiper_r = bottom / (1.f+bottom*(k->feed_g + 1.f/27.f + 1.f/(12.f+RC(.027f))));
    k->link_g = 1.f/(k->wiper_r + 22.f + RC(.0022f));
    k->junction_r = 47.f/(1.f+47.f*k->link_g);
    k->clip_g = 1.f/(RC(1.f)+k->junction_r);
    k->diode_r = 1.f/(1.f/(1.f+RC(1.f))+k->clip_g);

    k->port_scale = .950f/k->diode_r;
    k->diode_slope = 1.f + k->diode_r*(.030f/.02585f);

    // At the inverting treble stage the wiper sees R21 on the input side
    // and R23 on the feedback side. DC gain magnitude is R24/R22 = 1.
    float gi = 1.f/(1.8f+10.f*(1.f-treble));
    float gf = 1.f/(4.7f+10.f*treble);
    k->tone_hi = (.01f+gi)/(.01f+gf);
    float pole_r = (.01f+gf)/(.01f*(gi+gf));
    k->tone_lp = RC(.0039f)/(RC(.0039f)+pole_r);
}

// C15 and R25 feed a 10k level pot with the 100k output pull-down at its wiper.
INLINE void configure_level(Coeff *k, float level)
{
    float bottom = 10.f*level;
    float loaded = parallel(bottom,100.f);
    float total = 10.56f-bottom+loaded;
    k->volume = loaded/total;
    // Normalize the clean branch to unity at the original Level 50 setting.
    const float half_loaded=500.f/105.f;
    const float half_gain=half_loaded/(10.56f-5.f+half_loaded);
    k->dry_volume=k->volume/half_gain;
    k->out_lp = RC(4.7f)/(total+RC(4.7f));
}

// Invert e = v + 2 R Is sinh(v/Vt), Is = 15 uA, Vt = 25.85 mV.
// Rational fit at R = 950 ohms. Transform the Thevenin excitation to
// this reference port using an inexpensive preliminary voltage estimate.
INLINE float diode(float e, const Coeff *k)
{
    float abs_e = __builtin_fabsf(e);
    float guess = e / (k->diode_slope + 8.f*abs_e);
    float ref = guess + k->port_scale*(e-guess);
    float a = __builtin_fabsf(ref);
    float num = 1.f/(1.f+.950f*.030f/.02585f) + a*(4.624399f+a*(15.924003f+a*2.708678f));
    float den = 1.f+a*(9.425680f+a*(76.040565f+a*(122.563766f+a*12.724964f)));
    return ref*num/den;
}

INLINE float wet_sample(Channel *s, const Coeff *k, float dry)
{
    // 1 normalized full-scale peak represents 1 V peak at the input jack.
    float x = (1000.f/1010.f)*(dry-lowpass(dry, RC(.1f)/(1010.f+RC(.1f)), &s->input));

    // C3 feeds both the non-inverting input and FF1. The first gang's
    // grounded wiper splits its track between the input and feedback networks.
    const float r6c = parallel(10.f, RC(.068f)), r19c = parallel(15.f, RC(1.f));
    float e5 = s->c5 * (10.f/(10.f+RC(.068f)));
    float e16 = s->c16 * (15.f/(15.f+RC(1.f)));
    float node = k->pre_r*((x-s->c3)*(1.f/RC(.1f)) + e5*k->pre_g + e16*(1.f/(1.5f+r19c)));
    float ia = (node-e5)*k->pre_g, ib = (node-e16)*(1.f/(1.5f+r19c));
    s->c3 += 2.f*RC(.1f)*(ia+ib);
    s->c5 = 2.f*(e5+r6c*ia)-s->c5;
    float ff1 = e16+r19c*ib;
    s->c16 = 2.f*ff1-s->c16;

    float plus = ia*k->pot_a;
    float current = plus*k->amp_hi + (k->amp_lo-k->amp_hi)*lowpass(plus,k->amp_lp,&s->amp_current);
    float amp = plus + lowpass(422.f*current,RC(.000390f)/(422.f+RC(.000390f)),&s->feedback);
    if (amp > 4.5f) amp = 4.5f;
    if (amp < -4.5f) amp = -4.5f;

    // FF2 and diode currents meet through C11/R15 as well as at the
    // virtual-earth summer. Solve the loaded junction before updating any cap.
    const float r4 = parallel(5.1f,RC(.068f));
    const float rf = 1.f/(1.f/r4 + 1.f/1.5f + 1.f/(1.f+RC(.39f)));
    float vf = rf*((x-s->c4*(5.1f/(5.1f+RC(.068f))))*(1.f/r4) + s->c6*(1.f/(1.f+RC(.39f))));
    float vw = k->wiper_r*(vf*k->feed_g+s->c12*(1.f/(12.f+RC(.027f))));
    float vj = k->junction_r*(vw-s->c11)*k->link_g;
    float drive = amp-s->c9;
    float excitation = k->diode_r*(drive*(1.f/(1.f+RC(1.f)))+(vj+s->c10)*k->clip_g);
    float vd = diode(excitation,k);
    float i10 = (vd-s->c10-vj)*k->clip_g;
    float junction = vj+k->junction_r*i10;
    float i11 = (vw-s->c11-junction)*k->link_g;
    float wiper = vw-k->wiper_r*i11;
    float feed = vf-rf*(vf-wiper)*k->feed_g;
    float i12 = (wiper-s->c12)*(1.f/(12.f+RC(.027f)));
    s->c4 = 2.f*(x-feed)-s->c4;
    s->c6 += (2.f*RC(.39f)/(1.f+RC(.39f)))*(feed-s->c6);
    s->c9 += (2.f*RC(1.f)/(1.f+RC(1.f)))*(drive-vd);
    s->c10 += 2.f*RC(1.f)*i10;
    s->c11 += 2.f*RC(.0022f)*i11;
    s->c12 += 2.f*RC(.027f)*i12;

    // Inverting summer followed by inverting active treble: positive net polarity.
    float sum = lowpass(392.f*(ff1*(1.f/15.f)+junction*(1.f/47.f)+wiper*(1.f/27.f)+i12),
                        RC(.000820f)/(392.f+RC(.000820f)),&s->sum);
    float tone = k->tone_hi*sum + (1.f-k->tone_hi)*lowpass(sum,k->tone_lp,&s->tone);
    return k->volume*(tone-lowpass(tone,k->out_lp,&s->output));
}

INLINE float approach(float cur, float goal, float step)
{
    if (goal > cur+step) return cur+step;
    if (goal < cur-step) return cur-step;
    return goal;
}

void llfx_process(void *memory, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Kentaur *s = memory;
    uint32_t controls;
    __builtin_memcpy(&controls, p, sizeof controls);
    if (!s->ready || controls != s->controls) {
        s->controls = controls;
        s->target_gain = p[0]*.01f;
        s->target_treble = p[1]*.01f;
        s->target_level = p[2]*.01f;
        s->target_mix = p[3]*.01f;
        if (!s->ready) {
            s->gain = s->target_gain;
            s->treble = s->target_treble;
            s->level = s->target_level;
            s->mix = s->target_mix;
            configure(&s->coeff, s->gain, s->treble);
            configure_level(&s->coeff, s->level);
            s->ready = 1;
        }
    }
    const float step = 1.f/(.020f*LLFX_SAMPLE_RATE);
    while (frames) {
        // The coefficient slew has a four-frame cadence shared by both ABI
        // lengths. With stationary pots the entire buffer uses one set.
        unsigned run = frames;
        if (s->gain != s->target_gain || s->treble != s->target_treble) {
            s->gain = approach(s->gain, s->target_gain, 4.f*step);
            s->treble = approach(s->treble, s->target_treble, 4.f*step);
            configure(&s->coeff, s->gain, s->treble);
            if (run > 4) run = 4;
        }
        frames -= run;
        for (; run; --run, pcm += 2) {
            if (s->level != s->target_level) {
                s->level = approach(s->level, s->target_level, step);
                configure_level(&s->coeff, s->level);
            }
            if (s->mix != s->target_mix) s->mix = approach(s->mix, s->target_mix, step);
            float input = llfx_mono(pcm)*(1.f/8388608.f);
            float wet = wet_sample(&s->channel,&s->coeff,input);
            if (s->mix == 0.f && s->coeff.dry_volume == 1.f) continue;
            for (unsigned ch = 0; ch < 2; ++ch) {
                float dry = pcm[ch]*(s->coeff.dry_volume*(1.f/8388608.f));
                float mixed = s->mix == 1.f ? wet : dry + s->mix*(wet-dry);
                float out = mixed*8388608.f;
                // The ABI requires a signed 24-bit output word.
                if (out > 8388607.f) out = 8388607.f;
                if (out < -8388608.f) out = -8388608.f;
                pcm[ch] = (int32_t)out;
            }
        }
    }
}
