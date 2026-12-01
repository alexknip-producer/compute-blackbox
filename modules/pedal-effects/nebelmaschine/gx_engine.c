// SPDX-License-Identifier: GPL-3.0-only
// Adapted from NEBULA's gx_engine.c by the NEBULA/OpenPocket contributors.
// COMPUTE port, November 2026. See README.md for the source revision.
#include "gx_engine.h"
#include "levels.h"

_Static_assert(sizeof(Nebel) == 66552, "manifest state size");

INLINE float random01(Nebel *e)
{
    uint32_t x = e->random;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    e->random = x;
    return (x >> 8) * (1.f / 16777216.f);
}

INLINE float clamp(float x, float low, float high)
{
    return x < low ? low : x > high ? high : x;
}

// Two Newton steps. Only used for positive control/voice gains.
INLINE float root(float x)
{
    if (x <= 0.f) return 0.f;
    union { float value; uint32_t bits; } r = {x};
    r.bits = 0x5f375a86u - (r.bits >> 1);
    float a = r.value;
    a *= 1.5f - .5f*x*a*a;
    a *= 1.5f - .5f*x*a*a;
    return x*a;
}

INLINE float smooth(float x) { return x*x*(3.f-2.f*x); }

INLINE float window(float phase, float shape)
{
    float edge = phase < .5f ? phase : 1.f-phase;
    float hann = smooth(2.f*edge);
    if (shape >= 1.f) {
        float tukey = edge >= .1f ? 1.f : smooth(10.f*edge);
        return hann + (shape-1.f)*(tukey-hann);
    }
    // NEBULA's 4% attack, exponential decay and 3% closing ramp.
    float pluck = 25.f*phase;
    if (phase >= .04f) {
        float x = (phase-.04f)*(5.5f/16.f);
        pluck = 1.f-x+.5f*x*x;
        pluck *= pluck; pluck *= pluck; pluck *= pluck; pluck *= pluck;
        if (phase > .97f) pluck *= edge*(1.f/.03f);
    }
    return pluck + shape*(hann-pluck);
}

// Two six-bit dB scales fit alongside the granular controls in a 16-byte preset.
INLINE float output_gain(unsigned value)
{
    if (!value) return 0.f;
    return llfx_level_gain(value <= 4 ? 2*value-1 : value+4);
}

INLINE void controls(Nebel *e, const uint8_t *p)
{
    e->size = GX_RATE*.001f*llfx_bits(p,0,10);
    unsigned sync = llfx_bits(p,118,5);
    unsigned density = llfx_bits(p,10,7);
    float hz = sync ? llfx_sync_hz(p,1.f) : density<=100 ?
               .5f*exp2_control(density*.073219281f) :
               80.f*exp2_control((density-100)*.046779052f);
    float dense = !sync && density>100 ? (density-100)*(1.f/27.f) : 0.f;
    e->density = hz / GX_RATE;
    e->voice_limit = 8+(unsigned)(dense*8.f+.999f);
    e->jitter = sync ? 0.f : 1.f - llfx_bits(p,123,5)/31.f;
    float shape = .02f*llfx_bits(p,17,7);
    if (!e->random || shape != e->shape) e->window_pending = 65;
    e->shape = shape;
    e->pitch = (int)llfx_bits(p,24,6)-24;
    e->spread = llfx_bits(p,30,7)*.01f;
    e->scale = llfx_bits(p,37,3);
    e->reverse = llfx_bits(p,40,7)*.01f;
    e->position = llfx_bits(p,47,11)*24.f;
    float spray = llfx_bits(p,58,5)/31.f;
    e->spray = GX_RATE*spray*spray;
    e->scan = ((int)llfx_bits(p,63,5)-15)/15.f;
    e->motion_rate = (.02f/GX_RATE)*exp2_control(llfx_bits(p,71,5)*.256960f);
    e->depth = llfx_bits(p,76,5)/31.f;
    e->glide = ((int)llfx_bits(p,81,5)-12)/12.f;
    e->width = llfx_bits(p,113,5)/31.f;

    int tone = (int)llfx_bits(p,86,7)-50;
    float lp = tone < 0 ? 10500.f*exp2_control(tone*.0781378f) : 10500.f;
    float hp = tone > 0 ? 20.f*exp2_control(tone*.1245764f) : 20.f;
    e->lowpass = 1.f-exp2_control(lp*(-9.06472f/GX_RATE));
    e->highpass = 1.f-exp2_control(hp*(-9.06472f/GX_RATE));
    unsigned feedback = llfx_bits(p,93,7);
    e->return_mix = feedback>75 ? (feedback-75)*.04f : 0.f;
    e->feedback = feedback<=75 ? feedback*.009f : .675f+.319f*e->return_mix;
    e->extreme = dense>e->return_mix ? dense : e->return_mix;
    float input = 1.f-.7f*e->feedback;
    e->input_gain = input+e->return_mix*(.53f-input);

    float dry_target = output_gain(llfx_bits(p,100,7));
    // Match the stereo cloud RMS to a centered dry input at factory density.
    // The +4.5 dB trim is outside the feedback loop.
    float wet_target = (1.678804f-.35f*e->extreme) * output_gain(llfx_bits(p,107,6));
    if (dry_target != e->dry_target || wet_target != e->wet_target) e->gain_ramp = 512;
    e->dry_target = dry_target;
    e->wet_target = wet_target;
    float rms = e->shape < 1.f ? .325f + .287f*e->shape :
                .612f + .323f*(e->shape-1.f);
    e->norm = 1.f/(rms*root(clamp(e->density*e->size,1.f,e->voice_limit)));
}

INLINE void freeze_control(Nebel *e, const uint8_t *p, int first)
{
    unsigned foot = llfx_bits(p,70,1), latch_mode = llfx_bits(p,69,1);
    unsigned assignment = foot + 4*latch_mode;
    unsigned which = LLFX_FOOT_UP;
    uint8_t count = llfx_foot_presses(p,which);
    if (e->cancel!=p[LLFX_HOLD_CANCEL]) e->latch=0;
    else if (first) e->latch = foot && latch_mode && (count & 1);
    else if (assignment != e->assignment) e->latch = 0;
    else if (foot && latch_mode) e->latch ^= (count ^ e->last_press) & 1;
    e->cancel=p[LLFX_HOLD_CANCEL];
    e->last_press = count;
    e->assignment = assignment;
    unsigned frozen = llfx_bits(p,68,1) || (foot && (latch_mode ? e->latch : llfx_foot_held(p,which)));
    if (frozen != e->frozen) {
        e->frozen = frozen;
        if (!frozen) {
            e->scan_offset = 0.f;
            e->resume_from = e->history[(e->write-1)&GX_MASK];
            e->resume_left = 128;
        }
    }
}

INLINE int scale_offset(Nebel *e)
{
    unsigned range = (unsigned)(e->spread*24.f+.5f);
    int octaves = (int)(range/12);
    int octave = (int)(random01(e)*(2*octaves+1))-octaves;
    // Scale degrees packed as four-bit semitone offsets (the first is 0).
    unsigned notes = 0, count = 1;
    if (e->scale == 2) { notes = 0x70; count = 2; }
    if (e->scale == 3) { notes = 0xb975420; count = 7; }
    if (e->scale == 4) { notes = 0xa875320; count = 7; }
    if (e->scale == 5) { notes = 0xa7530; count = 5; }
    int note = (int)((notes >> (4*(unsigned)(random01(e)*count))) & 15) + 12*octave;
    if (note > (int)range) note -= 12;
    if (note < -(int)range) note += 12;
    return note > (int)range ? 0 : note;
}

INLINE void spawn(Nebel *e)
{
    if (e->voices >= e->voice_limit) return;
    float tri = 4.f*(e->motion < .5f ? e->motion : 1.f-e->motion)-1.f;
    float lfo = tri*(2.f-(tri < 0.f ? -tri : tri))*e->depth;
    float st = e->pitch + lfo*.3f;
    if (e->spread > 0.f) st += e->scale ? (float)scale_offset(e) :
                               (2.f*random01(e)-1.f)*e->spread*12.f;
    float glide = exp2_control(e->glide);
    float rate = clamp(exp2_control(st/12.f),.03125f,8.f/(glide > 1.f ? glide : 1.f));
    if (random01(e) < e->reverse) rate = -rate;
    float end_rate = rate*glide, write_rate = e->frozen ? 0.f : 1.f;
    float towards = clamp((rate > end_rate ? rate : end_rate)-write_rate,0.f,8.f);
    float away = clamp(write_rate-(rate < end_rate ? rate : end_rate),0.f,9.f);
    // Bound the whole monotone glide, including its interior extremum relative
    // to the recorder. Shorten an extreme transposition to fit the history.
    const float guard = 320.f;
    float len = e->size, travel = towards+away;
    if (travel*len > GX_HISTORY-2.f*guard) len = (GX_HISTORY-2.f*guard)/travel;
    float d = e->position + random01(e)*e->spray + lfo*(.2f*GX_RATE);
    if (e->frozen) {
        d += e->scan_offset;
        d -= GX_HISTORY*(int)(d/GX_HISTORY);
        if (d < 0.f) d += GX_HISTORY;
    }
    d = clamp(d,guard+towards*len,GX_HISTORY-guard-away*len);
    Grain *g = e->grains;
    while (g->remaining) ++g;
    ++e->voices;
    g->pos = (e->write << 16) - (uint32_t)(d*65536.f);
    g->rate = 65536.f*rate;
    g->remaining = (unsigned)len;
    float inverse_len = 1.f/g->remaining;
    g->increment = (uint32_t)(4294967296.f*inverse_len);
    g->multiplier = exp2_control(e->glide*inverse_len);
    g->phase = 0;
    float pan = .5f+(random01(e)-.5f)*e->width;
    g->left = root(1.f-pan);
    g->right = root(pan);
}

INLINE float ring_at(const int16_t *r, uint32_t pos, int recirculate, float *linear)
{
    unsigned i = pos >> 16;
    float t = (pos & 65535)*(1.f/65536.f);
    float a = r[(i-1)&GX_MASK], b = r[i&GX_MASK], c = r[(i+1)&GX_MASK], d = r[(i+2)&GX_MASK];
    if (recirculate) *linear = b+t*(c-b);
    float c1 = .5f*(c-a), c2 = a-2.5f*b+2.f*c-.5f*d, c3 = .5f*(d-a)+1.5f*(b-c);
    return ((c3*t+c2)*t+c1)*t+b;
}

// Unity through the knee, bounded smoothly before converting to PCM16.
INLINE float soft_record(float x)
{
    float magnitude = __builtin_fabsf(x);
    if (magnitude <= 24576.f) return x;
    float excess = magnitude-24576.f;
    float shaped = 24576.f+excess/(1.f+excess*(1.f/8191.f));
    return x<0.f ? -shaped : shaped;
}

INLINE float convert(Filter *f, float x)
{
    // Both low-pass sections use b1 = 2*b0 for unity passband gain.
    return filter(f+1,(Poles){1.f,-.313856551f,.455936891f},
                  filter(f,(Poles){.058872744f,-.226658571f,.051437586f},x,2.f),2.f);
}

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Nebel *e = state;
    int first = !e->random;
    unsigned bpm = llfx_master_bpm(p);
    if (bpm < LLFX_MIN_BPM || bpm > LLFX_MAX_BPM) bpm = LLFX_DEFAULT_BPM;
    unsigned i = 0;
    while (i < 16 && e->saved[i] == p[i]) ++i;
    if (i < 16 || e->bpm != bpm) {
        for (; i<16; ++i) e->saved[i] = p[i];
        controls(e,p);
        e->bpm = bpm;
    }
    if (first) {
        e->random = 0x9e3779b9;
        e->dry = e->dry_target;
        e->wet = e->wet_target;
        e->gain_ramp = 0;
        e->countdown = 1.f;
    }
    freeze_control(e,p,first);
    int recirculate = e->return_mix>0.f && !e->frozen;
    for (unsigned k=0; k<frames; k+=2, pcm+=4) {
        float x = convert(e->dec,llfx_mono(pcm)*(1.f/256.f));
        (void)convert(e->dec,llfx_mono(pcm+2)*(1.f/256.f));
        if (!e->frozen) {
            float s = soft_record(x*e->input_gain + e->fb_last*e->feedback);
            // Join the two recording segments locally. Repeated releases
            // anchor to the last value actually written, even mid-ramp.
            if (e->resume_left) {
                float mix = (128-e->resume_left)*(1.f/128.f);
                s = e->resume_from + mix*(s-e->resume_from);
                --e->resume_left;
            }
            e->history[e->write] = (int16_t)s;
            e->write = (e->write+1)&GX_MASK;
        } else {
            e->scan_offset -= e->scan;
            if (e->scan_offset >= GX_HISTORY) e->scan_offset -= GX_HISTORY;
            if (e->scan_offset < 0.f) e->scan_offset += GX_HISTORY;
        }
        e->motion = wrap1(e->motion+e->motion_rate);
        e->countdown += e->density;
        if (e->countdown >= 1.f) {
            e->countdown -= 1.f + (random01(e)-.5f)*e->jitter;
            spawn(e);
        }
        // Refresh one point per tick after a Shape edit (2.71 ms per sweep).
        // Continued edits keep the cursor moving. The first sweep completes
        // before a new instance can read its first captured sample.
        if (e->window_pending) {
            unsigned point = e->window_cursor;
            e->window[point] = window(point*(1.f/64.f),e->shape);
            e->window_cursor = point == 64 ? 0 : point+1;
            --e->window_pending;
        }
        float sum[2] = {0,0};
        float returned = 0.f, return_weight = 0.f;
        for (unsigned v=0; v<GX_VOICES; ++v) {
            Grain *g = &e->grains[v];
            if (!g->remaining) continue;
            unsigned point = g->phase >> 26;
            float frac = ((g->phase >> 10) & 65535)*(1.f/65536.f);
            float amp = e->window[point] + frac*(e->window[point+1]-e->window[point]);
            // A change in recording speed can take an existing trajectory
            // across the newest/oldest join. Dip just this voice on either
            // side and silence the four-point interpolator across the join.
            unsigned edge = ((g->pos >> 16) - e->write + 258u) & GX_MASK;
            if (edge < 516) {
                int distance = (int)edge-258;
                if (distance < 0) distance = -distance;
                amp *= (distance > 2 ? distance-2 : 0)*(1.f/256.f);
            }
            float linear = 0.f;
            float s = ring_at(e->history,g->pos,recirculate,&linear)*amp;
            if (recirculate) {
                returned += linear*amp;
                return_weight += amp;
            }
            sum[0] += s*g->left; sum[1] += s*g->right;
            g->pos += (uint32_t)(int32_t)g->rate;
            g->rate *= g->multiplier;
            g->phase += g->increment;
            if (!--g->remaining) --e->voices;
        }
        if (e->gain_ramp && !--e->gain_ramp) {
            e->dry = e->dry_target;
            e->wet = e->wet_target;
        } else if (e->gain_ramp) {
            e->dry += (e->dry_target-e->dry)*.02f;
            e->wet += (e->wet_target-e->wet)*.02f;
        }
        float fb = 0.f;
        for (unsigned ch=0; ch<2; ++ch) {
            e->lp[ch] += e->lowpass*(sum[ch]*e->norm-e->lp[ch]);
            e->hp[ch] += e->highpass*(e->lp[ch]-e->hp[ch]);
            float cloud = e->lp[ch]-e->hp[ch];
            fb += cloud*(.5f/32768.f);
            if (e->extreme>0.f)
                cloud += e->extreme*(soft_record(cloud)-cloud);
            float a = convert(e->up[ch],cloud*512.f);
            float b = convert(e->up[ch],0.f);
            pcm[ch] = pcm24(pcm[ch]*e->dry+a*e->wet);
            pcm[2+ch] = pcm24(pcm[2+ch]*e->dry+b*e->wet);
        }
        fb = clamp(fb,-1.5f,1.5f);
        // The high-feedback return is independent of RMS makeup and pan.
        // Linear interpolation and positive envelope weights form a
        // bounded average of history, even with coherent grain phases.
        if (recirculate) e->fb_last = returned/(return_weight>1.f ? return_weight : 1.f);
        else e->fb_last = 32768.f*fb*(1.f-.148148f*fb*fb);
    }
}
