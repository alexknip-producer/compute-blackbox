// SPDX-License-Identifier: GPL-3.0-or-later
#include "../pitch-grains.h"
#include "../../ettorebox/math.h"
#define YIN_CLASSIC_RANGE
#include "../polyharm/yin.h"

enum { VOICES=4, MAX_DELAY=12000, DELAY_RING=MAX_DELAY+1, FIR_RADIUS=12, PITCH_RING=2816, FIR_RING=32,
       CONTROL_HOP=48, TIME_FADE=240, VOICE_BITS=51, FIRST_VOICE=52 };
enum { ALGO=0, MODE=2, KEY=3, SCALE=7, WINDOW_POS=11, GLIDE=16, DRIFT=21,
       SYNC=26, LOOP_MS=27, LOOP_DIV=34, LOOP_FB=39, DRY=46 };
enum { VOL=0, PITCH=6, DEGREE=12, DETUNE=17, TIME_MS=24, TIME_DIV=31, FB=36, PAN=43 };

typedef struct {
    int16_t pcm[DELAY_RING];
    unsigned age;
} DelayLine;

typedef struct {
    unsigned current, target, request, fade;
} Tap;

typedef struct {
    DelayLine delay;
    // Store the filtered slot signal plus this voice's return once, before
    // either head reads it. Clean downward voices read the shared input.
    float history[PITCH_RING+WINDOW], fir[FIR_RING*2];
    float kernel[FIR_RADIUS+1];
    Grain heads;
    Tap tap;
    float gain, gain_target, left, right, pan_left, pan_right;
    float feedback, fb_target, previous, ratio, pitch_mix;
    float drift, drift_goal, cutoff;
    uint32_t random_state;
    int pitch, degree, detune;
    unsigned drift_ticks, age, clean_age, glide_left, alignment_shared;
    float glide_step;
} Voice;

typedef struct {
    History input;
    Voice voice[VOICES];
    DelayLine loop;
    Tap loop_tap;
    Yin yin;
    uint8_t previous_values[32];
    unsigned clock, local_write, initialized, tracking, poly, diatonic, bpm, tick;
    unsigned scale, key, note, pending;
    unsigned glide;
    float period, width, width_target, random_depth, dry, dry_target, loop_fb, loop_target;
} Quad;
_Static_assert(sizeof(Quad)==186516,"manifest state size");

INLINE float smooth(float a,float b,float step) { return a+(b-a)*step; }
INLINE float gain_db(unsigned value) { return value ? exp2_control(((int)value-61)*.166096405f) : 0.f; }

INLINE unsigned time_frames(const uint8_t *p,unsigned ms,unsigned division,float beat)
{
    if (!llfx_bits(p,SYNC,1)) return ms*96;
    if (!division) return 0;
    unsigned choice=division-1;
    float base=beat*(1u<<(choice/3))*.125f;
    unsigned feel=choice%3;
    unsigned frames=(unsigned)((division==16 ? 4.f*beat :
        base*(feel==0 ? 2.f/3.f : feel==2 ? 1.5f : 1.f))+.5f);
    return frames<=MAX_DELAY ? frames : DELAY_RING;
}

// Two full-scale units of PCM16 headroom. Truncation toward zero also
// lets the last quantization step of a feedback tail decay to silence.
INLINE int16_t to_pcm16(float x)
{
    float sample=x*16384.f;
    return (int16_t)(sample>32767.f ? 32767.f : sample< -32768.f ? -32768.f : sample);
}

INLINE float soft_knee(float x,float start,float limit)
{
    float mag=__builtin_fabsf(x);
    if (mag<=start) return x;
    float over=mag-start, room=limit-start;
    return __builtin_copysignf(start+room*over/(room+over),x);
}

INLINE void delay_store(DelayLine *d,unsigned stamp,float x)
{
    d->pcm[stamp]=to_pcm16(soft_knee(x,1.8f,2.f));
    if (d->age<MAX_DELAY) ++d->age;
}

typedef struct { float past, direct; } TapValue;

INLINE TapValue delay_read(const DelayLine *d,unsigned stamp,unsigned frames)
{
    if (!frames) return (TapValue){0.f,1.f};
    if (frames>d->age) return (TapValue){0.f,0.f};
    unsigned at=(stamp<frames ? stamp+DELAY_RING : stamp)-frames;
    return (TapValue){d->pcm[at]*(1.f/16384.f),0.f};
}

INLINE TapValue delay_tap(const DelayLine *d,Tap *tap,unsigned stamp)
{
    if (!tap->fade && tap->request!=tap->current) {
        tap->target=tap->request;
        tap->fade=TIME_FADE;
    }
    TapValue a=delay_read(d,stamp,tap->current);
    if (!tap->fade) return a;
    TapValue b=delay_read(d,stamp,tap->target);
    float t=tap->fade*(1.f/TIME_FADE);
    if (!--tap->fade) tap->current=tap->target;
    return (TapValue){smooth(b.past,a.past,t),smooth(b.direct,a.direct,t)};
}

INLINE unsigned scale_mask(unsigned scale)
{
    volatile unsigned index=scale;
    // One bit per pitch class. Natural minor and modes use their own masks.
    if (index==1) return 0x5ad;
    if (index==2) return 0x6ad;
    if (index==3) return 0x5ab;
    if (index==4) return 0xad5;
    if (index==5) return 0x6b5;
    if (index==6) return 0x56b;
    if (index==7) return 0x9ad;
    if (index==8) return 0xaad;
    return 0xab5;
}

INLINE int degree_shift(const Quad *s,int degree)
{
    if (!degree) return 0;
    unsigned mask=scale_mask(s->scale);
    int pc=(s->note+12-s->key)%12;
    int closest=pc;
    for (unsigned d=0;!(mask&(1u<<(closest+12)%12));++d) {
        closest=pc+(int)((d+2)/2)*(d&1 ? -1 : 1);
    }
    int target=closest;
    int direction=degree<0 ? -1 : 1;
    for (;degree;degree-=direction)
        do { target+=direction; } while (!(mask&(1u<<((target+36)%12))));
    return target-pc;
}

INLINE void track_sample(Quad *s,float x)
{
    float period=yin_feed(&s->yin,x,0);
    if (period<0.f) return;
    if (!period || s->yin.error>s->yin.energy*.28f) {
        s->pending=0;
        // Hold the last reliable note and period across releases and noisy attacks.
        return;
    }

    float pitch=69.f+eb_logf((48000.f/440.f)/period)*17.31234f;
    unsigned note=(unsigned)(pitch+.5f);
    if (s->note && __builtin_fabsf(pitch-s->note)<.66f) note=s->note;
    if (s->note!=note && s->pending!=note) {
        s->pending=note;
        return;
    }
    s->note=s->pending=note;
    s->period=period;
    if (!s->poly) {
        // A whole number of periods between heads makes the overlap coherent.
        unsigned cycles=(unsigned)(.5f*POLY_PITCH_WIDTH/period+.5f);
        s->width_target=period>1100.f ? period : 2.f*period*(cycles ? cycles : 1);
    }
}

INLINE int controls_changed(Quad *s,const uint8_t *p)
{
    unsigned changed=0;
    for (unsigned i=0;i<32;i+=4) {
        uint32_t old,new;
        __builtin_memcpy(&old,s->previous_values+i,4);
        __builtin_memcpy(&new,p+i,4);
        changed|=old^new;
        __builtin_memcpy(s->previous_values+i,&new,4);
    }
    return changed!=0;
}

INLINE void controls(Quad *s,const uint8_t *p,unsigned bpm,int cold)
{
    s->bpm=bpm;
    unsigned poly=llfx_bits(p,ALGO,1);
    s->diatonic=llfx_bits(p,MODE,1);
    unsigned tracking=!poly || s->diatonic;
    if (s->tracking!=tracking) {
        yin_reset(&s->yin);
        s->note=s->pending=0;
        s->period=0.f;
    }
    s->tracking=tracking;
    s->key=llfx_bits(p,KEY,4);
    s->scale=llfx_bits(p,SCALE,4);
    unsigned window=llfx_bits(p,WINDOW_POS,5);
    // Position 16 has the exact reference width (31.746 ms).
    if (poly) s->width_target=POLY_PITCH_WIDTH+((int)window-16)*40.f;
    else if (!s->period || s->poly) s->width_target=POLY_PITCH_WIDTH;
    s->poly=poly;
    if (cold) s->width=s->width_target;
    unsigned glide=llfx_bits(p,GLIDE,5);
    s->glide=384*glide;
    s->random_depth=llfx_bits(p,DRIFT,5)*.01f;
    float beat=2880000.f/bpm;
    s->dry_target=gain_db(llfx_bits(p,DRY,6));
    s->loop_target=llfx_bits(p,LOOP_FB,7)*.01f;
    s->loop_tap.request=time_frames(p,llfx_bits(p,LOOP_MS,7),llfx_bits(p,LOOP_DIV,5),beat);
    if (!s->loop_tap.request || s->loop_tap.request>MAX_DELAY) s->loop_target=0.f;
    if (!s->loop.age) s->loop_tap.current=s->loop_tap.request;
    if (cold) s->dry=s->dry_target;
    float total_l=0.f,total_r=0.f;
    for (unsigned i=0;i<VOICES;++i) {
        Voice *v=&s->voice[i];
        unsigned b=FIRST_VOICE+i*VOICE_BITS;
        v->gain_target=gain_db(llfx_bits(p,b+VOL,6));
        v->pitch=(int)llfx_bits(p,b+PITCH,6)-24;
        v->degree=(int)llfx_bits(p,b+DEGREE,5)-14;
        v->detune=(int)llfx_bits(p,b+DETUNE,7)-50;
        v->fb_target=llfx_bits(p,b+FB,7)*.01f;
        float pan=llfx_bits(p,b+PAN,8)*.005f;
        v->pan_left=eb_sqrtf(1.f-pan);
        v->pan_right=eb_sqrtf(pan);
        total_l+=v->gain_target*v->pan_left;
        total_r+=v->gain_target*v->pan_right;
        v->tap.request=time_frames(p,llfx_bits(p,b+TIME_MS,7),llfx_bits(p,b+TIME_DIV,5),beat);
        if (!v->delay.age) v->tap.current=v->tap.request;
        if (cold) {
            v->random_state=0x9e3779b9u*(i+1);
            v->left=v->pan_left; v->right=v->pan_right;
            v->feedback=v->fb_target;
        }
    }
    // Preserve a solo voice's level. Reserve sum headroom for coherent voices.
    float sum=total_l>total_r ? total_l : total_r;
    if (sum>1.f) for (unsigned i=0;i<VOICES;++i) s->voice[i].gain_target/=sum;
    if (cold) for (unsigned i=0;i<VOICES;++i) s->voice[i].gain=s->voice[i].gain_target;
}

INLINE void update_voice(Quad *s,Voice *v,int tick)
{
    int pitch=s->diatonic ? (s->note ? degree_shift(s,v->degree) : 0) : v->pitch;
    if (tick && s->random_depth>0.f) {
        if (!v->drift_ticks) {
            v->random_state=v->random_state*1664525u+1013904223u;
            v->drift_goal=(int)(v->random_state>>16)*(2.f/65536.f)-1.f;
            v->drift_ticks=100+(v->random_state&255);
        }
        --v->drift_ticks;
        v->drift=smooth(v->drift,v->drift_goal,.005f);
    }
    float semi=pitch+v->detune*.01f+v->drift*s->random_depth;
    float target=exp2_control(semi*(1.f/12.f));
    if (target!=v->heads.inc || !s->glide || !v->age) {
        v->heads.inc=target;
        v->glide_left=v->age ? s->glide : 0;
        if (v->glide_left) v->glide_step=(target-v->ratio)/v->glide_left;
        else v->ratio=target;
    }
}

// A normalized 25-tap Blackman-windowed sinc before upward resampling.
// Generate only on a bandwidth change. sin(k*x) uses one trig pair and
// the two-term recurrence. The window constants fold into the LLFX text.
INLINE void set_cutoff(Voice *v,float ratio)
{
    if (ratio<=1.f) return;
    float cutoff=.46f/ratio;
    if (__builtin_fabsf(cutoff-v->cutoff)<.00025f) return;
    v->cutoff=cutoff;
    float angle=TWOPI_F*cutoff, prev=0.f, sn=eb_sinf(angle), cs=2.f*eb_cosf(angle);
    float sum=v->kernel[0]=2.f*cutoff;
#define TAP(k,window_over_pi_k) do { \
    v->kernel[k]=sn*(window_over_pi_k); sum+=2.f*v->kernel[k]; \
    float next=cs*sn-prev; prev=sn; sn=next; \
} while (0)
    TAP(1,0.3107682944f);
    TAP(2,0.1445402528f);
    TAP(3,0.0852962597f);
    TAP(4,0.0537676313f);
    TAP(5,0.0342133206f);
    TAP(6,0.0213582217f);
    TAP(7,0.0128259019f);
    TAP(8,0.0072740452f);
    TAP(9,0.0038055445f);
    TAP(10,0.0017630408f);
    TAP(11,0.0006573726f);
    TAP(12,0.0001423263f);
#undef TAP
    float norm=1.f/sum;
    for (unsigned i=0;i<=FIR_RADIUS;++i) v->kernel[i]*=norm;
}

INLINE float cubic(float a,float b,float c,float d,float t)
{
    return b+.5f*t*(c-a+t*(2.f*a-5.f*b+4.f*c-d+t*(3.f*(b-c)+d-a)));
}

INLINE float filtered_input(Voice *v,unsigned w,float x,int retune)
{
    unsigned at=w&(FIR_RING-1);
    v->fir[at]=v->fir[at+FIR_RING]=x;
    const float *center=v->fir+at+FIR_RING-FIR_RADIUS;
    if (v->ratio<=1.f) return center[0];
    if (retune || !v->cutoff) set_cutoff(v,v->ratio);
    float y=v->kernel[0]*center[0];
    for (int k=1;k<=FIR_RADIUS;++k) y+=v->kernel[k]*(center[-k]+center[k]);
    return y;
}

INLINE float read_head(const float *ring,unsigned w,unsigned capacity,float delay)
{
    unsigned n=(unsigned)delay;
    unsigned end=(w+capacity+1-n)%capacity;
    const float *x=ring+(end<WINDOW ? end+capacity : end)-1;
    return cubic(x[1],x[0],x[-1],x[-2],delay-n);
}

// At ordinary settings the first pass retains unity gain. Above 50%
// feedback, scale injection so even a coherent sustained input stays bounded.
INLINE float injection(float feedback)
{
    return feedback>.5f ? 2.f*(1.f-feedback) : 1.f;
}

INLINE float run_voice(Quad *s,Voice *v,unsigned stamp,unsigned w,float input,int retune)
{
    v->gain=smooth(v->gain,v->gain_target,.0125f);
    v->left=smooth(v->left,v->pan_left,.0125f);
    v->right=smooth(v->right,v->pan_right,.0125f);
    v->feedback=smooth(v->feedback,v->fb_target,.008f);
    if (v->glide_left) {
        if (--v->glide_left) v->ratio+=v->glide_step;
        else v->ratio=v->heads.inc;
    }
    int shifting=__builtin_fabsf(v->ratio-1.f)>1.e-5f || v->heads.inc!=1.f;
    v->pitch_mix=v->age ? smooth(v->pitch_mix,shifting ? 1.f : 0.f,.016f) : shifting;
    TapValue tap=delay_tap(&v->delay,&v->tap,stamp);
    float feedback=v->feedback;
    float send=injection(feedback*(1.f-tap.direct*(1.f-v->pitch_mix)));
    float returned=feedback*(tap.past+tap.direct*v->pitch_mix*v->previous);
    float direct=send*input+returned;
    unsigned pos=s->local_write;
    float band=filtered_input(v,w,direct,retune);
    v->history[pos]=band;
    if (pos<WINDOW) v->history[pos+PITCH_RING]=band;
    if (v->age<PITCH_RING) ++v->age;
    if (feedback>.000001f || v->ratio>1.f) v->clean_age=0;
    else if (v->clean_age<PITCH_RING) ++v->clean_age;
    float signal=direct;
    if (shifting || v->pitch_mix>.0001f) {
        Grain *g=&v->heads;
        int sola=s->poly || !s->period;
        // Reserve correlation lookahead when returning from a bass window.
        float width=s->width;
        if (sola && width>POLY_PITCH_WIDTH+600.f) width=POLY_PITCH_WIDTH+600.f;
        float inc=(1.f-v->ratio)/width;
        if (!sola) {
            g->step=g->pending=0;
            float next=wrap1(g->phase+inc);
            if ((next<.5f)!=(g->phase<.5f)) {
                unsigned head=__builtin_fabsf(next-g->phase)>.5f ? 0 : 1;
                // With a one-period bass window, delay the second head by a
                // further half period. Change offsets only on the silent head.
                g->offset[head]=head && s->period>1100.f ? .5f*s->period : 0.f;
            }
        }
        // After a complete unfiltered history, the shared input has the same
        // samples and can supply both SOLA and the two interpolated reads.
        int shared=v->clean_age==PITCH_RING || (!v->cutoff && !v->feedback && !v->fb_target);
        const float *source=shared ? s->input.ring : v->history;
        unsigned capacity=shared ? RING : PITCH_RING;
        unsigned cursor=shared ? w : pos;
        if (g->pending && v->alignment_shared!=(unsigned)shared) g->pending=g->step=0;
        v->alignment_shared=shared;
        unsigned guard=shared ? FIR_RADIUS : 0;
        unsigned guide=(cursor+capacity-guard)%capacity;
        PitchHeads h=pitch_heads_ring(g,sola ? source : 0,capacity,guide,width,inc);
        float a=shared || h.first+2<v->age ? read_head(source,cursor,capacity,h.first+guard) : 0.f;
        float b=shared || h.second+2<v->age ? read_head(source,cursor,capacity,h.second+guard) : 0.f;
        signal=smooth(direct,smooth(b,a,h.gain),v->pitch_mix);
    } else {
        v->heads.step=v->heads.pending=0;
    }
    delay_store(&v->delay,stamp,signal);
    v->previous=signal;
    return v->gain*(tap.past+tap.direct*signal);
}

// Smooth output knee only when the dry + wet sum approaches full scale.
INLINE int32_t mix_output(float dry,float wet)
{
    float threshold=__builtin_fabsf(dry);
    if (threshold<.94f) threshold=.94f;
    return pcm24(soft_knee(dry+wet,threshold,1.f)*8388608.f);
}

void llfx_process(void *state,const uint8_t *port,int32_t *pcm,unsigned frames)
{
    Quad *s=state;
    const uint8_t *p=llfx_parameter_data(port);
    unsigned bpm=llfx_master_bpm(port);
    if (bpm<LLFX_MIN_BPM || bpm>LLFX_MAX_BPM) bpm=LLFX_DEFAULT_BPM;
    int cold=!s->initialized;
    int changed=controls_changed(s,p);
    if (cold || changed || bpm!=s->bpm) {
        controls(s,p,bpm,cold);
        s->initialized=1;
    }
    unsigned active=0;
    for (unsigned v=0;v<VOICES;++v) {
        Voice *voice=&s->voice[v];
        if (voice->gain_target>0.f || voice->gain>.00001f) active|=1u<<v;
        else {
            voice->gain=voice->feedback=voice->previous=voice->pitch_mix=0.f;
            voice->delay.age=0;
            if (voice->age) {
                volatile float *fir=voice->fir;
                for (unsigned j=0;j<2*FIR_RING;++j) fir[j]=0.f;
                voice->age=voice->clean_age=0;
                voice->cutoff=0.f;
            }
            voice->heads.step=voice->heads.pending=0;
            voice->tap.fade=0;
            voice->tap.current=voice->tap.request;
        }
    }
    const int32_t *raw=active && s->tracking ? llfx_raw_input(port) : 0;
    if (s->tracking && !raw && (s->yin.filled || s->yin.samples)) { yin_reset(&s->yin); s->pending=0; }
    unsigned w=s->input.write;
    for (unsigned i=0;i<frames;++i,pcm+=2) {
        unsigned stamp=s->clock;
        if (raw) {
            int32_t x=llfx_raw_input_sample(raw,i,0)+llfx_raw_input_sample(raw,i,1);
            track_sample(s,x*(1.f/16777216.f));
        }
        float input=llfx_mono(pcm)*(1.f/8388608.f);
        s->input.ring[w]=input;
        if (w<WINDOW) s->input.ring[w+RING]=input;
        s->width=smooth(s->width,s->width_target,.001f);
        int retune=!s->tick || (changed && !i) || (cold && !i);
        float left=0.f,right=0.f;
        for (unsigned mask=active; mask; mask&=mask-1) {
            Voice *v=&s->voice[__builtin_ctz(mask)];
            if (retune) update_voice(s,v,!s->tick);
            float wet=run_voice(s,v,stamp,w,input,retune);
            left+=wet*v->left;
            right+=wet*v->right;
        }
        if (s->loop_target>0.f) {
            s->loop_fb=smooth(s->loop_fb,s->loop_target,.008f);
            float echo=delay_tap(&s->loop,&s->loop_tap,stamp).past*s->loop_fb;
            delay_store(&s->loop,stamp,(left+right)*.5f*injection(s->loop_fb)+echo);
            left+=echo; right+=echo;
        } else {
            s->loop_fb=0.f;
            s->loop.age=s->loop_tap.fade=0;
            s->loop_tap.current=s->loop_tap.request;
        }
        s->dry=smooth(s->dry,s->dry_target,.0125f);
        pcm[0]=mix_output(pcm[0]*(s->dry/8388608.f),left);
        pcm[1]=mix_output(pcm[1]*(s->dry/8388608.f),right);
        s->tick=s->tick+1==CONTROL_HOP ? 0 : s->tick+1;
        s->clock=stamp+1==DELAY_RING ? 0 : stamp+1;
        if (++s->local_write==PITCH_RING) s->local_write=0;
        w=(w+1)&MASK;
    }
    s->input.write=w;
}
