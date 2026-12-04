// SPDX-License-Identifier: GPL-3.0-or-later
// OpenPocket cab_make / cab_detail / cab_detail_run, fixed-rate LLFX port.
#include "../dsp.h"

typedef struct { float b0,b1,b2,a1,a2; } Biquad;
typedef struct { float feedback,alpha,amplitude; } Peak;
typedef struct { float a1,a2,b; } Mode;
typedef struct {
    Filter filter[8], resonator[6];
    float ring[64];
    unsigned write;
} Channel;
typedef struct {
    Channel channel;
    Biquad f[8];
    Mode mode[6];
    Peak peak[3];
    float lp_hz, lp_q, gain, frac;
    unsigned count, tap, model_key, tone_key;
} State;

_Static_assert(sizeof(State) == 672, "module.json state_bytes");

// Volatile model dispatch prevents the pi32 compiler emitting relocated tables.
#include "voicings.h"

INLINE void peak(Biquad *f, Peak p, float gain)
{
    float a = p.amplitude * gain;
    float alpha = p.alpha/a;
    float inv = 1.f/(1.f+alpha);
    f->b0 = (1.f+p.alpha*a)*inv;
    f->b1 = f->a1 = p.feedback*inv;
    f->b2 = (1.f-p.alpha*a)*inv;
    f->a2 = (1.f-alpha)*inv;
}

INLINE void lowpass(Biquad *f, float hz, float q)
{
    // Half-angle polynomial on [0, 0.73] across all six model/Mic ranges.
    float x = hz*(3.14159265359f/48000.f), xx = x*x;
    float sn = x*(1.f+xx*(-1.f/6+xx*(1.f/120+xx*(-1.f/5040+xx/362880))));
    float cs = 1.f+xx*(-.5f+xx*(1.f/24+xx*(-1.f/720+xx/40320)));
    float alpha = sn*cs/q, inv = 1.f/(1.f+alpha);
    f->b0 = f->b2 = sn*sn*inv;
    f->b1 = 2.f*f->b0;
    f->a1 = -2.f*(1.f-2.f*sn*sn)*inv;
    f->a2 = (1.f-alpha)*inv;
}

INLINE void configure(State *s, const uint8_t *p)
{
    unsigned model = p[0], model_key = model+1;
    unsigned key = p[1] + ((unsigned)p[2]<<8) + ((unsigned)p[3]<<16);
    if (s->model_key == model_key && s->tone_key == key) return;
    if (s->model_key != model_key) {
        unsigned old_count = s->count;
        load_model(s,model);
        // OpenPocket retains the filter history across like topologies and
        // the cone/mic history across all six models. New instances start zeroed.
        Channel *c = &s->channel;
        if (old_count != s->count || s->model_key == 7) {
            for (unsigned k=0; k<8; ++k) c->filter[k] = (Filter){0,0};
        }
        if (s->model_key == 7) {
            for (unsigned k=0; k<6; ++k) c->resonator[k] = (Filter){0,0};
            for (unsigned k=0; k<64; ++k) c->ring[k] = 0.f;
            c->write = 0;
        }
    }
    s->model_key = model_key;
    s->tone_key = key;
    float body = ((int)p[1]-50)*.02f, bright = ((int)p[2]-50)*.02f;
    float mic = p[3]*.01f;
    unsigned n = s->count;
    peak(&s->f[1],s->peak[0],exp2_control(body*(5.f*3.321928095f/40.f)));
    peak(&s->f[n-4],s->peak[1],exp2_control(bright*(5.f*3.321928095f/40.f)));
    peak(&s->f[n-3],s->peak[2],exp2_control(bright*(3.f*3.321928095f/40.f)));
    float cutoff = s->lp_hz*(.65f+.7f*mic);
    lowpass(&s->f[n-2],cutoff,s->lp_q);
    lowpass(&s->f[n-1],1.15f*cutoff,s->lp_q*(.8f/.9f));
    float delay = (.00002f+(1.f-mic)*.00006f)*48000.f;
    s->tap = (unsigned)delay;
    s->frac = delay-(float)s->tap;
    s->gain = .70794578f * calibrated_gain(model,body,bright,mic*2.f-1.f);
}

INLINE void render(State *s, Channel *c, int32_t *pcm, unsigned frames, float gain, unsigned mode, const int32_t *raw)
{
    float audio[16], previous[16];
    for (unsigned i=0; i<frames; ++i) audio[i] = (float)llfx_mono(pcm+2*i);
    for (unsigned k=0; k<s->count; ++k) {
        Biquad f = s->f[k];
        float z1 = c->filter[k].z1, z2 = c->filter[k].z2;
        for (unsigned i=0; i<frames; ++i) {
            float x = audio[i], y = f.b0*x+z1;
            z1 = f.b1*x-f.a1*y+z2;
            z2 = f.b2*x-f.a2*y;
            audio[i] = y;
        }
        c->filter[k].z1 = z1;
        c->filter[k].z2 = z2;
    }
    unsigned w = c->write;
    float *ring = c->ring;
    for (unsigned i=0; i<frames; ++i) {
        previous[i] = ring[w];
        w = (w+1)&63;
        float x = ring[w] = audio[i];
        unsigned at = w-s->tap;
        float y = .8f*x + (.2f*(1.f-s->frac))*ring[at&63] + (.2f*s->frac)*ring[(at-1)&63];
        if (s->model_key <= 2) {
            y -= .01f*(ring[(w-36)&63]+ring[(w-40)&63])
                 + .025f*(ring[(w-37)&63]+ring[(w-39)&63]) + .03f*ring[(w-38)&63];
        }
        audio[i] = y;
    }
    c->write = w;
    for (unsigned k=0; k<6; ++k) {
        Mode r = s->mode[k];
        float y1 = c->resonator[k].z1, y2 = c->resonator[k].z2;
        for (unsigned i=0; i<frames; ++i) {
            float y = r.a1*y1+r.a2*y2+r.b*previous[i];
            y2 = y1;
            y1 = y;
            audio[i] += y;
        }
        c->resonator[k].z1 = y1;
        c->resonator[k].z2 = y2;
    }
    for (unsigned i=0; i<frames; ++i) {
        int32_t wet=pcm24(audio[i]*gain);
        if (mode==2) pcm[2*i]=raw ? llfx_raw_input_sample(raw,i,0) : 0;
        else if (!mode) pcm[2*i]=wet;
        pcm[2*i+1]=wet;
    }
}

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    State *s = state;
    float volume = p[4]*.01f;
    const int32_t *raw=p[5]==2 ? llfx_raw_input(p) : 0;
    if (p[0] >= 6) {
        s->model_key = 7;
        for (unsigned i=0; i<frames; ++i) {
            if (p[5]==2) pcm[2*i]=raw ? llfx_raw_input_sample(raw,i,0) : 0;
            else if (!p[5] && p[4]!=100) pcm[2*i]=pcm24((float)pcm[2*i]*volume);
            if (p[4]!=100) pcm[2*i+1]=pcm24((float)pcm[2*i+1]*volume);
        }
        return;
    }
    configure(s,p);
    render(s,&s->channel,pcm,frames,volume*s->gain,p[5],raw);
}
