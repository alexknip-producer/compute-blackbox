// SPDX-License-Identifier: GPL-3.0-only
#include "../dsp.h"

_Static_assert(LLFX_WET_FRAMES == 32, "transport compensation assumes 32-frame jobs");

// Each delay owns the arc from its write tap to the oldest permitted read.
// The whole layout rotates one cell per tick, so every address uses one mask.
enum {
    RING = 16384, MASK = RING - 1, PRED = 3000,
    PRE_L = 0, PRE_R = PRE_L + PRED + 1,
    IN_L1 = PRE_R + PRED + 1, IN_L2 = IN_L1 + 54,
    IN_R1 = IN_L2 + 128, IN_R2 = IN_R1 + 80,
    AP0 = IN_R2 + 164, AP1 = AP0 + 114, AP2 = AP1 + 174, AP3 = AP2 + 272,
    F0 = AP3 + 380, F1 = F0 + 1278, F2 = F1 + 1622, F3 = F2 + 2082
};
_Static_assert(F3 + 2587 < RING, "delay lines must be disjoint");

typedef struct {
    unsigned pred, len[4];
} Taps;

typedef struct {
    float in[4], out[4], dc;
} Channel;

typedef struct {
    Taps taps[2];
    unsigned bank, geometry, cursor, age;
    float fade;
    float gain, damping, diffusion, early, depth, rate, angle;
    float send, volume, phase_l, phase_r, peak;
    float pole[4];
    Channel channel[2];
} Control;

typedef struct {
    Control s;
    float ring[RING];
} Reverb;
_Static_assert(sizeof(Reverb) == 65732, "manifest state size");

INLINE float read_tap(const Reverb *r, unsigned base, unsigned n)
{
    return n <= r->s.age ? r->ring[(r->s.cursor + base + n) & MASK] : 0.f;
}

INLINE void write_tap(Reverb *r, unsigned base, float x)
{
    r->ring[(r->s.cursor + base) & MASK] = x;
}

INLINE float blended(const Reverb *r, unsigned base, unsigned old, unsigned next)
{
    float a = read_tap(r, base, old);
    if (r->s.fade == 0.f) return a;
    return a + r->s.fade * (read_tap(r, base, next) - a);
}

INLINE float diffuser(Reverb *r, unsigned base, unsigned n, float x, float g)
{
    float y = read_tap(r, base, n);
    float w = x - g * y;
    write_tap(r, base, w);
    return y + g * w;
}

// Half-band polyphase IIR. The two cascades approximate a half-sample
// relative delay over 0..9.65 kHz. Reverse the commutator on reconstruction.
INLINE float section(float *history, float x, float g)
{
    float y = *history + g * x;
    *history = x - g * y;
    return y;
}

INLINE float slow(float *s, float x)
{
    return section(s + 1, section(s, x, .075617f), .5337595f);
}

INLINE float fast(float *s, float x)
{
    return section(s + 1, section(s, x, .2729425f), .8290067f);
}

INLINE float down(Channel *c, int32_t even, int32_t odd)
{
    float x = .5f * (fast(c->in + 2, (float)even) + slow(c->in, (float)odd));
    c->dc += .003f * (x - c->dc);
    return x - c->dc;
}

INLINE float magnitude(float x) { return x < 0.f ? -x : x; }
INLINE float larger(float x, float y) { return x > y ? x : y; }

// Link both channels after reconstruction, including filter overshoots.
// Instant attack, 140 ms recovery; normal levels pass at unity.
INLINE void stereo_return(Control *s, int32_t *pcm, float l, float r)
{
    float le = slow(s->channel[0].out, l), lo = fast(s->channel[0].out + 2, l);
    float re = slow(s->channel[1].out, r), ro = fast(s->channel[1].out + 2, r);
    float peak = larger(larger(magnitude(le), magnitude(lo)), larger(magnitude(re), magnitude(ro)));
    s->peak = larger(peak, s->peak * .9997f);
    float trim = s->peak > 7460000.f ? 7460000.f / s->peak : 1.f;
    pcm[0] = (int32_t)(le * trim);
    pcm[1] = (int32_t)(re * trim);
    pcm[2] = (int32_t)(lo * trim);
    pcm[3] = (int32_t)(ro * trim);
}

INLINE float approach(float x, float target, float k)
{
    return x + k * (target - x);
}

INLINE void geometry(Taps *t, const uint8_t *p)
{
    float scale = (.38f + .0062f * p[1]) * (p[0] == 0 ? .49f : p[0] == 1 ? .76f : 1.f);
    unsigned pred = 24u * p[6];
    t->pred = pred > LLFX_WET_FRAMES ? pred - LLFX_WET_FRAMES : 0;
    t->len[0] = (unsigned)(1277.f * scale);
    t->len[1] = (unsigned)(1621.f * scale);
    t->len[2] = (unsigned)(2081.f * scale);
    t->len[3] = (unsigned)(2587.f * scale);
}

// Bilinear parametrization of a rotation. Each butterfly includes the
// normalization of the preceding sum/difference, independent of either LFO.
typedef struct { float c, s; } Rotation;
INLINE Rotation rotation(float t)
{
    float square = t * t;
    float norm = .70710678f / (1.f + square);
    return (Rotation){norm * (1.f - square), norm * (2.f * t)};
}

INLINE float limit_line(float x)
{
    return x < -134217728.f ? -134217728.f : x > 134217728.f ? 134217728.f : x;
}

INLINE float line(Reverb *r, unsigned base, unsigned i, const Taps *a, const Taps *b)
{
    float x = blended(r, base, a->len[i], b->len[i]);
    float y = approach(r->s.pole[i], x, r->s.damping);
    r->s.pole[i] = y;
    return y;
}

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Reverb *r = state;
    Control *s = &r->s;
    if (p[16]) {
        // Logical reset: invalidate every old tap without touching the audio ring.
        volatile uint8_t *bytes = (volatile uint8_t *)s;
        for (unsigned i = 0; i < sizeof(*s); ++i) bytes[i] = 0;
    }
    unsigned first = !s->geometry;
    unsigned key = 1u + p[0] + ((unsigned)p[1] << 8) + ((unsigned)p[6] << 16);
    unsigned bank = s->bank;
    Taps *a = &s->taps[bank], *b = &s->taps[bank ^ 1];
    if (key != s->geometry && s->fade == 0.f) {
        geometry(first ? a : b, p);
        if (!first) s->fade = 1.f / 1024.f;
        s->geometry = key;
    }
    float smooth = first ? 1.f : .032f;  // about 20 ms at the 32-frame job rate
    unsigned plate = p[0] == 0, hall = p[0] == 1;
    float size = .38f + .0062f * p[1];
    float decay = .01f * p[2];
    float rt = plate ? .45f + 8.f * decay * decay :
               hall ? .85f + 20.f * decay * decay : 3.f + 97.f * decay * decay;
    float diffusion = plate ? .71f : hall ? .56f : .65f;
    float mean = 1891.5f * size * (plate ? .49f : hall ? .76f : 1.f);
    // Low-frequency group delay of the feedback allpasses.
    mean += 234.f * (1.f - diffusion) / (1.f + diffusion);
    float feedback = exp2_control((-9.9657843f / 24000.f) * mean / rt);
    s->gain = approach(s->gain, feedback < .9985f ? feedback : .9985f, smooth);
    float bright = 1.f - .0089f * p[3];
    s->damping = approach(s->damping, .08f + .9f * bright * bright, smooth);
    s->diffusion = approach(s->diffusion, diffusion, smooth);
    s->early = approach(s->early, plate ? .52f : hall ? .27f : .08f, smooth);
    s->angle = approach(s->angle, plate ? .41f : hall ? .53f : .32f, smooth);
    s->depth = approach(s->depth, p[4] * (plate ? .0013f : hall ? .0037f : .0061f), smooth);
    float rate = .01f * p[5];
    s->rate = approach(s->rate, (.04f + 1.4f * rate * rate) * (plate ? 1.f : hall ? .83f : .47f), smooth);
    float dt = frames * (1.f / 48000.f);
    s->phase_l = wrap1(s->phase_l + s->rate * dt);
    s->phase_r = wrap1(s->phase_r + s->rate * (.737f * dt));
    Rotation sum_rotation = rotation(s->angle + s->depth * lfo_sin(s->phase_l));
    Rotation diff_rotation = rotation(s->angle + s->depth * lfo_sin(wrap1(s->phase_r + .311f)));

    float send_target = .01f * p[7], volume_target = .0125f * p[8];
    if (first) { s->send = send_target; s->volume = volume_target; }
    float inject = .12f + .56f * (1.f - s->gain);
    float g = s->diffusion;
    for (unsigned i = 0; i < frames; i += 2, pcm += 4) {
        s->send = approach(s->send, send_target, .0025f);
        s->volume = approach(s->volume, volume_target, .0025f);
        float in_l = down(&s->channel[0], pcm[0], pcm[2]) * s->send;
        float in_r = down(&s->channel[1], pcm[1], pcm[3]) * s->send;
        write_tap(r, PRE_L, in_l);
        write_tap(r, PRE_R, in_r);
        in_l = blended(r, PRE_L, a->pred, b->pred);
        in_r = blended(r, PRE_R, a->pred, b->pred);
        in_l = diffuser(r, IN_L2, 127, diffuser(r, IN_L1, 53, in_l, g), g);
        in_r = diffuser(r, IN_R2, 163, diffuser(r, IN_R1, 79, in_r, g), g);

        float y0 = line(r, F0, 0, a, b), y1 = line(r, F1, 1, a, b);
        float y2 = line(r, F2, 2, a, b), y3 = line(r, F3, 3, a, b);
        float plus0 = y0 + y2, plus1 = y1 + y3, diff0 = y0 - y2, diff1 = y1 - y3;
        float w0 = sum_rotation.c * plus0 - sum_rotation.s * plus1;
        float w1 = diff_rotation.c * diff0 - diff_rotation.s * diff1;
        float w2 = sum_rotation.s * plus0 + sum_rotation.c * plus1;
        float w3 = diff_rotation.s * diff0 + diff_rotation.c * diff1;
        float il = in_l * inject, ir = in_r * inject;
        write_tap(r, F0, limit_line(diffuser(r, AP0, 113, il + s->gain * w0, g)));
        write_tap(r, F1, limit_line(diffuser(r, AP1, 173, ir + s->gain * w1, g)));
        write_tap(r, F2, limit_line(diffuser(r, AP2, 271, -ir + s->gain * w2, g)));
        write_tap(r, F3, limit_line(diffuser(r, AP3, 379, il + s->gain * w3, g)));

        // Different projections of all four histories; both inputs excite the tank.
        float wet_l = .56f * (diff0 + plus1) + .31f * read_tap(r, F1, 149);
        float wet_r = .56f * (plus0 - diff1) - .31f * read_tap(r, F2, 211);
        stereo_return(s, pcm, (s->early * in_l + wet_l) * s->volume,
                      (s->early * in_r + wet_r) * s->volume);
        s->cursor = (s->cursor - 1) & MASK;
        if (s->age < PRED) ++s->age;
        if (s->fade > 0.f) {
            s->fade += 1.f / 1024.f;
            if (s->fade >= 1.f) {
                s->fade = 0.f;
                s->bank ^= 1;
                a = &s->taps[s->bank];
                b = &s->taps[s->bank ^ 1];
            }
        }
    }
}
