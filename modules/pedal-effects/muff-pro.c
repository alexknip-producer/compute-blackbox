// SPDX-License-Identifier: GPL-3.0-only
// Pitschmaschine's Green Russian Muff with RAT output filter (54.3).
// ADAA diode primitive adapted there from Pocket-Onyx fx_drive.c by 28spawn.
#include "dsp.h"

typedef struct {
    float last, primitive;
} Diode;
typedef struct {
    float input_lp, mid, tone;
    float up[8], down[8];
    Diode diode[2];
} Channel;
typedef struct {
    Channel channel[2];
    unsigned controls, stereo;
    float gain, level, mid_k, tone_k, blend;
} Muff;
_Static_assert(sizeof(Muff) == 212, "manifest state size");

// First-order ADAA: integral of the rational tanh, linear past saturation.
INLINE float primitive(float x)
{
    float a = __builtin_fabsf(x);
    if (a > 3.f) return a - .65163f;
    float v = x * x, arg = 1.f + v / 3.f, bias = 0.f;
    if (arg >= 2.f) {
        arg *= .5f;
        bias = .69314718f;
    }
    if (arg >= 2.f) {
        arg *= .5f;
        bias += .69314718f;
    }
    float z = (arg - 1.f) / (arg + 1.f), z2 = z * z;
    float ln = bias + 2.f * z * (1.f + z2 * (1.f / 3 + z2 * (.2f + z2 * (1.f / 7 + z2 / 9))));
    return v / 18.f + (4.f / 3) * ln;
}

INLINE float diode(Diode *s, float x)
{
    float f = primitive(x), delta = x - s->last;
    float y;
    if (__builtin_fabsf(delta) > .001f)
        y = (f - s->primitive) / delta;
    else {
        float mid = .5f * (x + s->last), sq = mid * mid;
        y = mid >= 3.f ? 1.f : mid <= -3.f ? -1.f : mid * (27.f + sq) / (27.f + 9.f * sq);
    }
    s->last = x;
    s->primitive = f;
    return y;
}

// Transposed allpass uses one state word per section of the donor's
// 4x polyphase oversampler. No interleaved scratch or per-block copies.
INLINE float allpass(float *z, float x, float a)
{
    float y = a * x + *z;
    *z = x - a * y;
    return y;
}
INLINE float even3(float *z, float x)
{
    return allpass(z + 2, allpass(z + 1, allpass(z, x, .062889286f), .424695820f), .782113520f);
}
INLINE float odd3(float *z, float x)
{
    return allpass(z + 2, allpass(z + 1, allpass(z, x, .224015205f), .616864442f), .927573355f);
}
INLINE float clip4(Channel *c, const Muff *s, float x)
{
    float a = .65f * diode(c->diode, x * (1.f / .65f));
    c->mid += s->mid_k * (a - c->mid);
    float b = .65f * diode(c->diode + 1, c->mid * (3.3f / .65f));
    c->tone += s->tone_k * (b - c->tone);
    return c->tone;
}
INLINE float second_stage(Channel *c, const Muff *s, float x)
{
    float even = clip4(c, s, allpass(c->up + 6, x, .132097462f));
    float odd = clip4(c, s, allpass(c->up + 7, x, .574998436f));
    return .5f * (allpass(c->down + 6, odd, .132097462f) + allpass(c->down + 7, even, .574998436f));
}

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Muff *s = state;
    unsigned key = 1u + p[0] + (p[2] << 8) + (p[4] << 16);
    if (s->controls != key) {
        s->controls = key;
        float dr = p[0] * .01f, level = p[4] * .01f;
        float trim = dr < .25f ? -28.f - 12.f * dr : dr < .75f ? -33.f + 8.f * dr : -36.f + 12.f * dr;
        float boost = level > .5f ? 16.f * (level - .5f) : 0.f;
        s->gain = exp2_control((9.f + 54.f * dr) * .1660964f);
        s->level = 2.f * level * exp2_control((trim + boost) * .1660964f);
        float pot = 1.f - p[2] * .01f;
        float resistance = 1500.f + 1250.f * (exp2_control(6.33985f * pot) - 1.f);
        s->tone_k = 1.f - exp2_control(-1.442695f / (192000.f * resistance * 3.3e-9f));
        float bright = pot < .4f ? (.4f - pot) * 2.5f : 0.f;
        s->mid_k = 1.f - exp2_control(-(1.f + 4.f * bright * bright) * (1.442695f / 45.12f));
    }
    float blend = p[6] * .01f;
    for (unsigned i = 0; i < frames; ++i, pcm += 2) {
        s->blend += .009f * (blend - s->blend);
        if (__builtin_fabsf(blend - s->blend) < .00001f) s->blend = blend;
        // A mono guitar needs only one 4x nonlinear path. On the first
        // stereo frame, seed the right channel with the common history.
        if (!s->stereo && pcm[0] != pcm[1]) {
            Channel *left = &s->channel[0], *right = &s->channel[1];
            right->input_lp = left->input_lp;
            right->mid = left->mid;
            right->tone = left->tone;
            for (unsigned j = 0; j < 8; ++j) {
                right->up[j] = left->up[j];
                right->down[j] = left->down[j];
            }
            right->diode[0] = left->diode[0];
            right->diode[1] = left->diode[1];
            s->stereo = 1;
        }
        for (unsigned ch = 0; ch <= s->stereo; ++ch) {
            Channel *c = s->channel + ch;
            float dry = pcm[ch] * (1.f / 8388608.f);
            c->input_lp += .00261457f * (dry - c->input_lp);
            float x = (dry - c->input_lp) * s->gain;
            float even = second_stage(c, s, even3(c->up, x));
            float odd = second_stage(c, s, odd3(c->up + 3, x));
            float wet = .5f * (even3(c->down, odd) + odd3(c->down + 3, even)) * s->level;
            pcm[ch] = pcm24((dry + s->blend * (wet - dry)) * 8388608.f);
        }
        if (!s->stereo) pcm[1] = pcm[0];
    }
}
