// SPDX-License-Identifier: GPL-3.0-only
#include "../dsp.h"

enum { RATE = 48000, MS = 48, CAPACITY = 200 * MS, MIN_CAPTURE = 5 * MS,
       TRANSITION = 24, SLICE = 8, PITCH_HOP = 16, GRAIN = 1, IDLE = 0, WAITING, RECORDING, READY };
#define ENGINE(p) llfx_bits(p, 0, 1)
#define CAPTURE(p) llfx_bits(p, 1, 8)
#define STRETCH(p) llfx_bits(p, 9, 8)
#define XFADE(p) llfx_bits(p, 17, 6)
#define MIX(p) llfx_bits(p, 23, 7)
#define SPREAD(p) llfx_bits(p, 30, 7)
#define ATTACK_LVL(p) llfx_bits(p, 37, 7)
#define AMP_ATTACK(p) llfx_bits(p, 44, 13)
#define AMP_RELEASE(p) llfx_bits(p, 57, 14)
#define GRAIN_SIZE(p) llfx_bits(p, 71, 8)
#define JITTER(p) llfx_bits(p, 79, 7)
#define ENV_ATT(p) llfx_bits(p, 86, 7)
#define ATT_TIME(p) llfx_bits(p, 93, 13)
#define ENV_REL(p) llfx_bits(p, 106, 7)
#define REL_TIME(p) llfx_bits(p, 113, 13)
#define LFO_DEPTH(p) llfx_bits(p, 126, 7)
#define LFO_RATE(p) llfx_bits(p, 133, 7)
#define HOLD_MODE(p) llfx_bits(p, 140, 1)
#define RETRIG_RATE(p) llfx_bits(p, 141, 7)
#define SYNC(p) llfx_bits(p, 148, 5)
#define FOOT_MODE(p) llfx_bits(p, 153, 1)
#define PEDAL_HOLD(p) llfx_bits(p, 154, 1)
#define SENS(p) llfx_bits(p, 155, 7)
#define CAP_OFFSET(p) llfx_bits(p, 162, 7)
#define TRIG_GAP(p) llfx_bits(p, 169, 8)
#define CHANGE_FADE(p) llfx_bits(p, 177, 7)

typedef struct {
    float value, target, step;
    unsigned left;
} Ramp;

typedef struct {
    Ramp amp, pitch;
    float speed, speed_step;
    unsigned releasing, late_attack;
} Envelope;

typedef struct {
    float pos, begin, end, pan;
} Head;

typedef struct {
    Head head[2];
    float scan, blend, blend_step, loop_fade;
    unsigned engine, bank, newest, overlap, hop;
} Player;

typedef struct {
    int16_t pcm[2][CAPACITY];
    Envelope envelope[2];
    Player player[2];
    Ramp dry, wet, swap;
    uint32_t random;
    uint8_t values[24];
    uint8_t press, cancel, latch, held;
    unsigned active, primary, latest, valid, size[2];
    unsigned capture, writing, count, limit, wait;
    unsigned gap, quiet, armed, gate;
    int32_t input_peak;
    unsigned amp_attack, amp_release, pitch_attack, pitch_release;
    unsigned capture_frames, offset_frames, gap_frames, swap_frames, grain_frames;
    unsigned engine, next_trig, foot_mode, foot_enabled, retrig_mode;
    float threshold, fast, slow, gate_peak;
    float attack_gain, mix, loop_fade, scan_step, jitter, spread;
    float env_att, env_rel, depth, lfo_step, lfo_phase, lfo_pitch;
    float retrig_step, retrig_phase;
} Streckwerk;

_Static_assert(sizeof(Streckwerk) == 38904, "manifest state size");

INLINE unsigned max_u(unsigned a, unsigned b) { return a > b ? a : b; }
INLINE unsigned min_u(unsigned a, unsigned b) { return a < b ? a : b; }
INLINE float min_f(float a, float b) { return a < b ? a : b; }
INLINE float max_f(float a, float b) { return a > b ? a : b; }

INLINE void ramp_to(Ramp *r, float target, unsigned frames)
{
    if (r->target == target) return;
    r->target = target;
    r->left = frames;
    r->step = (target - r->value) / frames;
}

INLINE float ramp_tick(Ramp *r)
{
    if (r->left) r->value = --r->left ? r->value + r->step : r->target;
    return r->value;
}

static __attribute__((noinline)) void configure(Streckwerk *s, const uint8_t *p)
{
    unsigned rate = RETRIG_RATE(p), stretch = STRETCH(p);
    s->engine = ENGINE(p);
    s->next_trig = HOLD_MODE(p);
    s->foot_mode = FOOT_MODE(p);
    s->foot_enabled = PEDAL_HOLD(p);
    s->capture_frames = MS * max_u(20, min_u(200, CAPTURE(p)));
    s->offset_frames = MS * CAP_OFFSET(p);
    s->gap_frames = MS * TRIG_GAP(p);
    s->swap_frames = max_u(TRANSITION, MS * CHANGE_FADE(p));
    s->grain_frames = MS * GRAIN_SIZE(p);
    s->amp_attack = max_u(TRANSITION, MS * AMP_ATTACK(p));
    s->amp_release = max_u(TRANSITION, MS * AMP_RELEASE(p));
    s->pitch_attack = MS * ATT_TIME(p);
    s->pitch_release = max_u(PITCH_HOP, MS * REL_TIME(p));
    s->env_att = ((int)ENV_ATT(p) - 48) * .25f;
    s->env_rel = ((int)ENV_REL(p) - 48) * .25f;
    s->attack_gain = ATTACK_LVL(p) * .01f;
    s->mix = MIX(p) * .01f;
    s->loop_fade = XFADE(p) * .01f;
    s->depth = LFO_DEPTH(p) * .1f;
    s->lfo_step = s->depth ? (.05f * PITCH_HOP / RATE) *
        exp2_control(LFO_RATE(p) * (8.64385619f / 120)) : 0.f;
    s->scan_step = stretch == 129 ? 0.f : 1.f / max_u(1, stretch);
    s->jitter = JITTER(p) * .01f;
    s->spread = SPREAD(p) * .01f;
    // The full scale of SENS moves the absolute onset threshold by 40 dB.
    s->threshold = 330.f * exp2_control(SENS(p) * (-6.64385619f / 100));
    s->retrig_mode = rate == 1;
    s->retrig_step = rate >= 2 ? (.5f / RATE) *
        exp2_control((rate - 2) * (8.64385619f / 120)) : 0.f;
    if (!rate) s->retrig_phase = 0.f;
}

INLINE float random_unit(Streckwerk *s)
{
    uint32_t x = s->random;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->random = x;
    return (x >> 8) * (1.f / 16777216);
}

INLINE float wrap_position(float x, float length)
{
    if (x < 0.f) x += length;
    return x >= length ? x - length : x;
}

INLINE void pan_head(Streckwerk *s, Head *h)
{
    h->pan = s->spread ? (2.f * random_unit(s) - 1.f) * s->spread : 0.f;
}

static __attribute__((noinline)) void loop_head(Streckwerk *s, Head *h, unsigned size)
{
    float trim = size * (.35f * s->jitter);
    h->begin = trim ? random_unit(s) * trim : 0.f;
    h->end = trim ? size - random_unit(s) * trim : size;
    h->pos = h->begin;
    pan_head(s, h);
}

INLINE void grain_head(Streckwerk *s, Player *p, Head *h)
{
    float size = s->size[p->bank];
    float offset = s->jitter ? (random_unit(s) - .5f) * s->jitter * size : 0.f;
    h->pos = wrap_position(p->scan + offset, size);
    pan_head(s, h);
}

INLINE unsigned grain_hop(Streckwerk *s, Player *p, float speed)
{
    // One hop per half window. At the current pitch the effective window
    // spans at most one tour through the captured material.
    unsigned span = (unsigned)(s->size[p->bank] / speed);
    return max_u(1, min_u(s->grain_frames, span) >> 1);
}

static __attribute__((noinline)) void start_player(Streckwerk *s, Player *p,
                                             unsigned bank, unsigned engine)
{
    p->bank = bank;
    p->engine = engine;
    p->newest = 0;
    p->scan = p->blend = p->blend_step = p->loop_fade = 0.f;
    p->overlap = 0;
    if (engine == GRAIN) {
        grain_head(s, p, &p->head[0]);
        p->hop = grain_hop(s, p, s->envelope[bank].speed);
    } else {
        loop_head(s, &p->head[0], s->size[bank]);
    }
}

INLINE float interpolate(const int16_t *pcm, float pos, unsigned size, unsigned cyclic)
{
    unsigned i = (unsigned)pos;
    unsigned j = i + 1;
    float a = pcm[i], b = j < size ? pcm[j] : cyclic ? pcm[0] : a;
    return a + (pos - i) * (b - a);
}

typedef struct { float mid, side; } Output;

INLINE void mix_heads(Output *out, float a, float ap, float b, float bp, float blend)
{
    a *= 1.f - blend;
    b *= blend;
    out->mid = a + b;
    out->side = a * ap + b * bp;
}

static __attribute__((noinline)) void grain_tick(Streckwerk *s, Player *p,
                                                float speed, Output *out)
{
    unsigned size = s->size[p->bank];
    const int16_t *pcm = s->pcm[p->bank];
    if (!p->hop) {
        unsigned hop = grain_hop(s, p, speed);
        p->hop = hop;
        p->blend = 0.f;
        p->blend_step = 1.f / hop;
        p->newest ^= 1;
        p->overlap = 1;
        grain_head(s, p, &p->head[p->newest]);
    }
    Head *head = &p->head[p->newest];
    float sample = interpolate(pcm, head->pos, size, 1);
    if (p->overlap) {
        Head *old = &p->head[p->newest ^ 1];
        float previous = interpolate(pcm, old->pos, size, 1);
        mix_heads(out, previous, old->pan, sample, head->pan, p->blend);
        old->pos = wrap_position(old->pos + speed, size);
        p->blend = min_f(1.f, p->blend + p->blend_step);
    } else {
        out->mid = sample;
        out->side = sample * head->pan;
    }
    head->pos = wrap_position(head->pos + speed, size);
    p->scan = wrap_position(p->scan + s->scan_step, size);
    --p->hop;
}

INLINE float loop_xfade(const Streckwerk *s, const Head *head)
{
    return (head->end - head->begin) * s->loop_fade;
}

static __attribute__((noinline)) void loop_tick(Streckwerk *s, Player *p,
                                               float speed, Output *out)
{
    unsigned size = s->size[p->bank];
    const int16_t *pcm = s->pcm[p->bank];
    Head *head = &p->head[p->newest];
    if (!p->overlap) {
        float remaining = head->end - head->pos;
        if (remaining <= 0.f) {
            loop_head(s, head, size);
        } else if (s->loop_fade && remaining <= loop_xfade(s, head)) {
            p->newest ^= 1;
            loop_head(s, &p->head[p->newest], size);
            p->blend = 0.f;
            Head *incoming = &p->head[p->newest];
            float span = min_f(remaining, .75f * (incoming->end - incoming->begin));
            p->loop_fade = 1.f / max_f(span, speed);
            p->overlap = 1;
            head = &p->head[p->newest];
        }
    }
    float sample = interpolate(pcm, min_f(head->pos, size - 1.f), size, 0);
    if (p->overlap) {
        Head *old = &p->head[p->newest ^ 1];
        float previous = interpolate(pcm, min_f(old->pos, size - 1.f), size, 0);
        mix_heads(out, previous, old->pan, sample, head->pan, p->blend);
        old->pos = min_f(old->pos + speed, old->end);
        p->blend += speed * p->loop_fade;
        if (p->blend >= 1.f) p->overlap = 0;
    } else {
        out->mid = sample;
        out->side = sample * head->pan;
    }
    head->pos += speed;
}

INLINE void start_envelope(Streckwerk *s, Envelope *e)
{
    e->amp.value = e->amp.target = 0.f;
    e->pitch.value = e->pitch.target = s->pitch_attack ? 0.f : s->env_att;
    e->amp.left = e->pitch.left = 0;
    e->releasing = 0;
    e->speed = 1.f;
    e->speed_step = 0.f;
    // A note that ended during capture still gets an audible start.
    e->late_attack = !s->gate && !s->next_trig && !s->held;
    ramp_to(&e->amp, 1.f, e->late_attack ? min_u(s->amp_attack, 20 * MS) : s->amp_attack);
    if (s->pitch_attack) ramp_to(&e->pitch, s->env_att, s->pitch_attack);
}

static __attribute__((noinline)) void articulate(Streckwerk *s, Envelope *e)
{
    if (!e->releasing) {
        e->releasing = 1;
        ramp_to(&e->amp, 0.f, s->amp_release);
        ramp_to(&e->pitch, e->pitch.value + s->env_rel, s->pitch_release);
    } else {
        e->releasing = 0;
        ramp_to(&e->amp, 1.f, s->amp_attack);
        ramp_to(&e->pitch, s->env_att, max_u(PITCH_HOP, s->pitch_attack));
    }
}

INLINE void envelope_gate(Streckwerk *s, Envelope *e)
{
    if ((!e->releasing && !s->gate && !s->held && !s->next_trig &&
         (!e->late_attack || !e->amp.left)) ||
        (e->releasing && (s->held || s->next_trig)))
        articulate(s, e);
}

INLINE void pitch_slice(Streckwerk *s, Envelope *e)
{
    Ramp *pitch = &e->pitch;
    if (!s->depth && !pitch->value && !pitch->left && e->speed == 1.f) {
        e->speed_step = 0.f;
        return;
    }
    if (pitch->left) {
        unsigned elapsed = min_u(pitch->left, SLICE);
        pitch->left -= elapsed;
        pitch->value = pitch->left ? pitch->value + elapsed * pitch->step : pitch->target;
    }
    float shift = pitch->value + s->lfo_pitch;
    float target = shift ? exp2_control(max_f(-24.f, min_f(24.f, shift)) * (1.f / 12)) : 1.f;
    e->speed_step = (target - e->speed) * (1.f / SLICE);
}

static __attribute__((noinline)) void select_player(Streckwerk *s, unsigned bank,
                                                   unsigned fade)
{
    s->primary ^= 1;
    start_player(s, &s->player[s->primary], bank, s->engine);
    s->swap.value = s->swap.target = 1.f;
    s->swap.left = 0;
    if (s->active) {
        s->swap.value = s->swap.target = 0.f;
        ramp_to(&s->swap, 1.f, fade);
    }
    s->active = 1;
}

INLINE void finish_capture(Streckwerk *s)
{
    s->capture = IDLE;
    if (s->count < MIN_CAPTURE) return;
    unsigned bank = s->writing;
    s->size[bank] = s->count;
    s->latest = bank;
    s->valid = 1;
    start_envelope(s, &s->envelope[bank]);
    select_player(s, bank, s->swap_frames);
    s->retrig_phase = 0.f;
}

INLINE unsigned detect(Streckwerk *s, float peak)
{
    // Peak followers with different falling times make attacks audible to
    // the detector even during a sustaining note. The low gate uses a third,
    // slower follower so a low bass cycle cannot close it.
    s->fast = max_f(peak, s->fast * .97938829f);
    s->slow += (peak - s->slow) * .00423214f;
    s->gate_peak = max_f(peak, s->gate_peak * .98925086f);
    float threshold = s->threshold;
    if (s->gate_peak >= threshold) {
        s->gate = 1;
        s->quiet = 0;
    } else if (s->gate && s->gate_peak < threshold * .55f) {
        s->quiet += SLICE;
        if (s->quiet >= 12 * MS) s->gate = 0;
    } else {
        s->quiet = 0;
    }
    s->gap -= min_u(SLICE, s->gap);
    if (s->fast < threshold || s->fast < 1.35f * s->slow) s->armed = 1;
    if (!s->armed || s->gap || s->fast < threshold || s->fast < 2.45f * s->slow ||
        peak < .88f * s->fast) return 0;
    s->armed = 0;
    s->gap = s->gap_frames;
    return 1;
}

INLINE void foot_control(Streckwerk *s, const uint8_t *port, unsigned reset)
{
    unsigned press = llfx_foot_presses(port, LLFX_FOOT_UP);
    unsigned cancel = port[LLFX_HOLD_CANCEL];
    if (reset || cancel != s->cancel || !s->foot_enabled || !s->foot_mode) {
        s->latch = 0;
    } else {
        s->latch ^= (press ^ s->press) & 1;
    }
    s->cancel = cancel;
    s->press = press;
    s->held = s->foot_enabled && (s->foot_mode ? s->latch : llfx_foot_held(port, LLFX_FOOT_UP));
    if (s->held) {
        s->capture = IDLE;
        if (!s->active && s->valid) {
            start_envelope(s, &s->envelope[s->latest]);
            select_player(s, s->latest, TRANSITION);
        }
    }
}

INLINE void render(Streckwerk *s, Player *p, Envelope *e, Output *out)
{
    if (p->engine == GRAIN) grain_tick(s, p, e->speed, out);
    else loop_tick(s, p, e->speed, out);
}

INLINE void dry_target(Streckwerk *s)
{
    float target = s->held ? 1.f : s->active && !s->capture ? 1.f - s->mix : s->attack_gain;
    ramp_to(&s->dry, target, TRANSITION);
}

// A span without a splice, wrap or gain change keeps the read positions
// and gains local. Capture, modulation and crossfades use the sample path.
static __attribute__((noinline)) void read_span(const int16_t *src, Head *head, Head *old,
                                                Player *p, float speed, float volume,
                                                float dry, int32_t *pcm, unsigned frames)
{
    float l = volume * (1.f + head->pan), r = volume * (1.f - head->pan);
    float pos = head->pos;
    if (old) {
        float old_l = volume * (1.f + old->pan), old_r = volume * (1.f - old->pan);
        float previous = old->pos, blend = p->blend, step = p->blend_step;
        for (unsigned i = 0; i < frames; ++i, pcm += 2) {
            unsigned at = (unsigned)pos, last = (unsigned)previous;
            float a = src[at], b = src[last];
            a += (pos - at) * (src[at+1] - a);
            b += (previous - last) * (src[last+1] - b);
            a *= blend;
            b *= 1.f - blend;
            float left = a * l + b * old_l, right = a * r + b * old_r;
            if (dry) {
                left += pcm[0] * dry;
                right += pcm[1] * dry;
            }
            pcm[0] = llfx_audio_sample(left);
            pcm[1] = llfx_audio_sample(right);
            pos += speed;
            previous += speed;
            blend = min_f(1.f, blend + step);
        }
        p->blend = blend;
        old->pos = previous;
    } else {
        for (unsigned i = 0; i < frames; ++i, pcm += 2) {
            unsigned at = (unsigned)pos;
            float a = src[at], b = src[at + 1];
            float sample = a + (pos - at) * (b - a);
            float left = sample * l, right = sample * r;
            if (dry) {
                left += pcm[0] * dry;
                right += pcm[1] * dry;
            }
            pcm[0] = llfx_audio_sample(left);
            pcm[1] = llfx_audio_sample(right);
            pos += speed;
        }
    }
    head->pos = pos;
}

INLINE unsigned render_span(Streckwerk *s, Player *p, Envelope *e, float volume,
                            int32_t *pcm, unsigned frames)
{
    Head *head = &p->head[p->newest], *old = 0;
    float size = s->size[p->bank], distance = e->speed * frames;
    // Leave a margin of one sample for the interpolator and accumulated
    // rounding error in the read positions and boundary comparisons.
    if (head->pos + distance >= size - 1.f) return 0;
    if (p->engine == GRAIN) {
        if (p->hop < frames) return 0;
        if (p->overlap) {
            old = &p->head[p->newest ^ 1];
            if (old->pos + distance >= size - 1.f) return 0;
        }
        p->hop -= frames;
        float scan = p->scan;
        for (unsigned j = 0; j < frames; ++j)
            scan = wrap_position(scan + s->scan_step, size);
        p->scan = scan;
    } else if (p->overlap || head->pos + distance + .02f >= head->end - loop_xfade(s, head)) {
        return 0;
    }
    read_span(s->pcm[p->bank], head, old, p, e->speed, volume * e->amp.value,
              s->dry.value, pcm, frames);
    return 1;
}

static __attribute__((noinline)) void process_slice(Streckwerk *s, int32_t *pcm,
                                                    unsigned frames, unsigned frame, float retrig)
{
    // One timing quantum across all DMA sizes. Detect the preceding quantum,
    // so the dry path is causal and every capture starts at the same sample.
    unsigned onset = detect(s, s->input_peak * (1.f / 2048));
    int32_t peak = 0;
    for (unsigned j = 0; j < 2*frames; ++j) {
        int32_t magnitude = __builtin_abs(pcm[j]);
        if (peak < magnitude) peak = magnitude;
    }
    s->input_peak = peak;
    if (onset && !s->held && !s->capture && !s->swap.left) {
        s->writing = s->valid ? s->latest ^ 1 : 0;
        s->capture = WAITING;
        s->wait = s->offset_frames;
        s->limit = s->capture_frames;
        s->count = 0;
    }
    if (!(frame & (PITCH_HOP - 1)) && s->depth && s->active) {
        float sine = lfo_sin(s->lfo_phase);
        s->lfo_pitch = s->depth * (sine + .225f * (sine * __builtin_fabsf(sine) - sine));
        s->lfo_phase = wrap1(s->lfo_phase + s->lfo_step);
    } else if (!s->depth) {
        s->lfo_pitch = 0.f;
    }
    Player *newest = &s->player[s->primary];
    Envelope *e = &s->envelope[newest->bank];
    Envelope *previous = &s->envelope[s->player[s->primary ^ 1].bank];
    if (s->active) {
        envelope_gate(s, e);
        pitch_slice(s, e);
        if (s->swap.left && previous != e) {
            envelope_gate(s, previous);
            pitch_slice(s, previous);
        }
    }
    dry_target(s);
    float wet_settled = 2048.f * s->wet.target;
    if (!s->capture && !s->dry.left && !s->wet.left) {
        if (!s->active && s->dry.value == 1.f) return;
        if (s->active && !s->swap.left && !retrig && newest->engine == s->engine &&
            !e->amp.left && e->amp.value && !e->speed_step &&
            render_span(s, newest, e, wet_settled, pcm, frames)) return;
    }

    for (unsigned i = 0; i < frames; ++i, pcm += 2) {
        if (s->capture == WAITING) {
            if (s->wait) --s->wait;
            else s->capture = s->gate ? RECORDING : IDLE;
        }
        if (s->capture == RECORDING) {
            s->pcm[s->writing][s->count++] = (int16_t)(llfx_mono(pcm) >> 11);
            if (s->count == s->limit || !s->gate) s->capture = READY;
        }
        if (s->capture == READY && !s->swap.left) {
            finish_capture(s);
            newest = &s->player[s->primary];
            previous = &s->envelope[s->player[s->primary ^ 1].bank];
            e = &s->envelope[newest->bank];
            dry_target(s);
        }

        Output out = {0.f, 0.f};
        if (s->active) {
            unsigned restart = 0;
            if (retrig) {
                s->retrig_phase += retrig;
                if (s->retrig_phase >= 1.f) {
                    s->retrig_phase -= 1.f;
                    restart = 1;
                }
            }
            if (!s->swap.left && (restart || newest->engine != s->engine)) {
                unsigned fade = newest->engine != s->engine ? 96 : 48;
                select_player(s, newest->bank, fade);
                newest = &s->player[s->primary];
                previous = e;
            }
            float amp = ramp_tick(&e->amp);
            e->speed += e->speed_step;
            render(s, newest, e, &out);
            if (s->swap.left) {
                Player *old = &s->player[s->primary ^ 1];
                float previous_amp = amp;
                if (previous != e) {
                    previous->speed += previous->speed_step;
                    previous_amp = ramp_tick(&previous->amp);
                }
                Output past;
                render(s, old, previous, &past);
                float blend = s->swap.value;
                ramp_tick(&s->swap);
                float a = blend * amp, b = (1.f - blend) * previous_amp;
                out.mid = out.mid * a + past.mid * b;
                out.side = out.side * a + past.side * b;
            } else {
                out.mid *= amp;
                out.side *= amp;
                if (e->releasing && !amp) {
                    s->active = 0;
                    dry_target(s);
                }
            }
        }

        float dry = ramp_tick(&s->dry);
        float wet = s->wet.left ? 2048.f * ramp_tick(&s->wet) : wet_settled;
        if (dry == 1.f && (!s->active || !wet)) continue;
        float left = wet * (out.mid + out.side), right = wet * (out.mid - out.side);
        if (dry) {
            left += pcm[0] * dry;
            right += pcm[1] * dry;
        }
        pcm[0] = llfx_audio_sample(left);
        pcm[1] = llfx_audio_sample(right);
    }
}

void llfx_process(void *state, const uint8_t *port, int32_t *pcm, unsigned frames)
{
    Streckwerk *s = state;
    const uint8_t *p = llfx_parameter_data(port);
    unsigned first = !s->random, changed = first;
    unsigned old_foot = s->foot_mode + 2 * s->foot_enabled;
    for (unsigned i = 0; i < sizeof s->values; i += 4) {
        // The last load also includes unused snapshot padding.
        uint32_t a, b;
        __builtin_memcpy(&a, s->values + i, 4);
        __builtin_memcpy(&b, p + i, 4);
        changed |= a ^ b;
        __builtin_memcpy(s->values + i, &b, 4);
    }
    if (changed) {
        float prior_pitch = s->env_att;
        configure(s, p);
        if (s->active && prior_pitch != s->env_att) {
            Envelope *e = &s->envelope[s->player[s->primary].bank];
            if (!e->releasing)
                ramp_to(&e->pitch, s->env_att, max_u(10 * MS, e->pitch.left));
        }
    }
    if (first) {
        s->random = 0xc07d1e97u;
        s->armed = 1;
        s->dry.value = s->dry.target = s->attack_gain;
        s->wet.value = s->wet.target = s->mix;
    }
    foot_control(s, port, first || old_foot != s->foot_mode + 2 * s->foot_enabled);
    float retrig = s->retrig_mode ? llfx_sync_hz(port, 0.f) * (1.f / RATE) : s->retrig_step;
    unsigned frame = llfx_clock_word(port, LLFX_AUDIO_FRAME);
    ramp_to(&s->wet, s->mix, TRANSITION);

    for (unsigned i = 0; i < frames; i += SLICE)
        process_slice(s, pcm + 2*i, min_u(SLICE, frames-i), frame+i, retrig);
}
