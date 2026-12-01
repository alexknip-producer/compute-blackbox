// SPDX-License-Identifier: GPL-3.0-or-later
#include "../pitch-grains.h"
#include "../../ettorebox/math.h"
#define YIN_CLASSIC_RANGE
#include "../polyharm/yin.h"

enum { VOICES=4, LIVE=1024, NEAR_DELAY=2048, MID_DELAY=3072, FAR_DELAY=6016,
       CLOCK_WRAP=2310144, CONTROL_HOP=48, TIME_FADE=240, VOICE_BITS=51, FIRST_VOICE=52 };
enum { ALGO=0, TRACK=1, MODE=2, KEY=3, SCALE=7, XFADE=11, GLIDE=16, RANDOM=21,
       SYNC=26, LOOP_MS=27, LOOP_DIV=34, LOOP_FB=39, DRY=46 };
enum { VOL=0, PITCH=6, DEGREE=12, DETUNE=17, TIME_MS=24, TIME_DIV=31, FB=36, PAN=43 };

typedef struct {
    int16_t live[LIVE], near[NEAR_DELAY], mid[MID_DELAY], far[FAR_DELAY];
    float sum4, sum16, sum64;
    unsigned age;
} DelayLine;

typedef struct {
    unsigned current, target, request, fade;
} Tap;

typedef struct {
    DelayLine delay;
    int16_t returned[RING];
    Grain heads;
    Tap tap;
    float gain, gain_target, left, right, pan_left, pan_right;
    float feedback, fb_target, previous, ratio, pitch_mix;
    float drift, drift_goal;
    uint32_t random_state;
    int pitch, degree, detune;
    unsigned drift_ticks;
} Voice;

typedef struct {
    History input;
    Voice voice[VOICES];
    DelayLine loop;
    Tap loop_tap;
    Yin yin;
    uint8_t previous_values[32];
    unsigned clock, initialized, tracking, poly, diatonic, bpm, tick;
    unsigned scale, key, note, pending, misses;
    float period, width, glide, random_depth, dry, dry_target, loop_fb, loop_target, loop_previous;
} Quad;
_Static_assert(sizeof(Quad)==173516,"manifest state size");

INLINE float clamp_unit(float x) { return x<-1.f ? -1.f : x>1.f ? 1.f : x; }
INLINE int16_t to_pcm16(float x) { return (int16_t)(clamp_unit(x)*32767.f); }
INLINE float from_pcm16(int16_t x) { return x*(1.f/32767.f); }
INLINE float smooth(float a,float b,float step) { return a+(b-a)*step; }
INLINE float gain_db(unsigned value) { return value ? exp2_control(((int)value-61)*.166096405f) : 0.f; }

INLINE unsigned time_frames(const uint8_t *p,unsigned ms,unsigned division,float beat)
{
    if (!llfx_bits(p,SYNC,1)) return ms*96;
    if (!division) return 0;
    if (division==16) return (unsigned)(4.f*beat+.5f);
    unsigned choice=division-1;
    float base=beat*(1u<<(choice/3))*.125f;
    unsigned feel=choice%3;
    return (unsigned)(base*(feel==0 ? 2.f/3.f : feel==2 ? 1.5f : 1.f)+.5f);
}

// The lower rates are cascaded box-filtered histories. All four run on
// absolute sample boundaries, allowing a crossfade between any two taps.
INLINE void delay_store(DelayLine *d,unsigned stamp,float x)
{
    d->live[stamp&(LIVE-1)]=to_pcm16(x);
    d->sum4+=x;
    if ((stamp&3)==3) {
        float near=d->sum4*.25f;
        d->near[(stamp>>2)&(NEAR_DELAY-1)]=to_pcm16(near);
        d->sum4=0;
        d->sum16+=near;
        if ((stamp&15)==15) {
            float mid=d->sum16*.25f;
            d->mid[(stamp>>4)%MID_DELAY]=to_pcm16(mid);
            d->sum16=0;
            d->sum64+=mid;
            if ((stamp&63)==63) {
                d->far[(stamp>>6)%FAR_DELAY]=to_pcm16(d->sum64*.25f);
                d->sum64=0;
            }
        }
    }
    if (d->age<384128) ++d->age;
}

INLINE float delay_interp(const int16_t *ring,unsigned count,unsigned frame,unsigned shift,
                          unsigned age,unsigned stamp)
{
    unsigned cell=frame>>shift;
    unsigned first=cell%count;
    unsigned next=first+1==count ? 0 : first+1;
    float frac=(frame&((1u<<shift)-1))*(1.f/(1u<<shift));
    unsigned sample=cell<<shift;
    float a=stamp-sample<age ? ring[first] : 0.f;
    float b=stamp-(sample+(1u<<shift))<age ? ring[next] : 0.f;
    return (a+frac*(b-a))*(1.f/32767.f);
}

INLINE float delay_read(const DelayLine *d,unsigned stamp,unsigned frames,float direct)
{
    if (!frames) return direct;
    if (frames>=d->age) return 0.f;
    if (frames<LIVE) return from_pcm16(d->live[(stamp-frames)&(LIVE-1)]);
    if (stamp<frames+31) stamp+=CLOCK_WRAP;
    if (frames<4*(NEAR_DELAY-2))
        return delay_interp(d->near,NEAR_DELAY,stamp-frames-1,2,d->age,stamp);
    if (frames<16*(MID_DELAY-2))
        return delay_interp(d->mid,MID_DELAY,stamp-frames-7,4,d->age,stamp);
    return delay_interp(d->far,FAR_DELAY,stamp-frames-31,6,d->age,stamp);
}

INLINE float delay_tap(DelayLine *d,Tap *tap,unsigned stamp,float input)
{
    delay_store(d,stamp,input);
    if (!tap->fade && tap->request!=tap->current) {
        tap->target=tap->request;
        tap->fade=TIME_FADE;
    }
    float a=delay_read(d,stamp,tap->current,input);
    if (!tap->fade) return a;
    float b=delay_read(d,stamp,tap->target,input);
    float y=smooth(b,a,tap->fade*(1.f/TIME_FADE));
    if (!--tap->fade) tap->current=tap->target;
    return y;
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
        if (s->misses<4 && ++s->misses==4) s->note=0;
        return;
    }
    s->misses=0;
    float pitch=69.f+eb_logf((48000.f/440.f)/period)*17.31234f;
    unsigned note=(unsigned)(pitch+.5f);
    if (s->note && __builtin_fabsf(pitch-s->note)<.66f) note=s->note;
    if (s->note!=note && s->pending!=note) {
        s->pending=note;
        return;
    }
    s->note=note;
    s->period=period;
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
    s->poly=llfx_bits(p,ALGO,1);
    s->diatonic=llfx_bits(p,TRACK,1) && llfx_bits(p,MODE,1);
    unsigned tracking=llfx_bits(p,TRACK,1) && (!s->poly || s->diatonic);
    if (s->tracking!=tracking) { yin_reset(&s->yin); s->note=s->pending=s->misses=0; }
    s->tracking=tracking;
    s->key=llfx_bits(p,KEY,4);
    s->scale=llfx_bits(p,SCALE,4);
    s->width=768.f+llfx_bits(p,XFADE,5)*40.f;
    unsigned glide=llfx_bits(p,GLIDE,5);
    s->glide=glide ? 1.f/(48.f+8.f*48.f*glide) : 1.f;
    s->random_depth=llfx_bits(p,RANDOM,5)*(.24f/31.f);
    float beat=2880000.f/bpm;
    s->dry_target=gain_db(llfx_bits(p,DRY,6));
    s->loop_target=llfx_bits(p,LOOP_FB,7)*.01f;
    s->loop_tap.request=time_frames(p,llfx_bits(p,LOOP_MS,7),llfx_bits(p,LOOP_DIV,5),beat);
    if (!s->loop_tap.request) s->loop_tap.request=1;
    if (cold) {
        s->dry=s->dry_target;
        s->loop_tap.current=s->loop_tap.request-1;
    }
    for (unsigned i=0;i<VOICES;++i) {
        Voice *v=&s->voice[i];
        if (!s->poly) {
            v->heads.step=v->heads.pending=0;
            v->heads.offset[0]=v->heads.offset[1]=0.f;
        }
        unsigned b=FIRST_VOICE+i*VOICE_BITS;
        v->gain_target=gain_db(llfx_bits(p,b+VOL,6));
        v->pitch=(int)llfx_bits(p,b+PITCH,6)-24;
        v->degree=(int)llfx_bits(p,b+DEGREE,5)-14;
        v->detune=(int)llfx_bits(p,b+DETUNE,7)-50;
        v->fb_target=llfx_bits(p,b+FB,7)*.01f;
        float pan=llfx_bits(p,b+PAN,8)*.005f;
        v->pan_left=eb_sqrtf(1.f-pan);
        v->pan_right=eb_sqrtf(pan);
        v->tap.request=time_frames(p,llfx_bits(p,b+TIME_MS,7),llfx_bits(p,b+TIME_DIV,5),beat);
        if (!v->delay.age) v->tap.current=v->tap.request;
        if (cold) {
            v->random_state=0x9e3779b9u*(i+1);
            v->left=v->pan_left; v->right=v->pan_right;
            v->ratio=1.f;
        }
    }
}

INLINE void update_voice(Quad *s,Voice *v)
{
    int pitch=s->diatonic && s->note ? degree_shift(s,v->degree) : v->pitch;
    if (s->random_depth>0.f) {
        if (!v->drift_ticks) {
            v->random_state=v->random_state*1664525u+1013904223u;
            v->drift_goal=(int)(v->random_state>>16)*(2.f/65536.f)-1.f;
            v->drift_ticks=100+(v->random_state&255);
        }
        --v->drift_ticks;
        v->drift=smooth(v->drift,v->drift_goal,.005f);
    }
    float semi=pitch+v->detune*.01f+v->drift*s->random_depth;
    v->heads.inc=exp2_control(semi*(1.f/12.f));
}

// Like PITSCHMASCHINE Classic, splice the quiet head at a whole number of
// tracked periods from the sounding head. Each voice keeps its own phase.
INLINE PitchHeads voice_heads(Quad *s,Voice *v,unsigned w)
{
    Grain *g=&v->heads;
    float inc=(1.f-v->ratio)/s->width;
    if (s->poly || !s->note)
        return pitch_heads(g,&s->input,w,s->width,inc);
    float old=g->phase, a=wrap1(old+inc), b=wrap1(a+.5f);
    float d0=3.f+a*s->width, d1=3.f+b*s->width;
    if ((old<.5f)!=(a<.5f)) {
        unsigned head=__builtin_fabsf(old-a)>.5f ? 0 : 1;
        float delta=head ? d0+g->offset[0]-d1 : d1+g->offset[1]-d0;
        float offset=delta-(int)(delta/s->period)*s->period;
        g->offset[head]=offset<0.f ? offset+s->period : offset;
    }
    g->step=g->pending=0;
    g->phase=a;
    float gain=lfo_sin(.5f*a);
    return (PitchHeads){d0+g->offset[0],d1+g->offset[1],gain*gain};
}

INLINE float return_read(Voice *v,unsigned w,float delay)
{
    unsigned n=(unsigned)delay;
    if (n>=v->delay.age) return 0.f;
    unsigned j=(w-n)&MASK;
    float a=v->returned[j], b=v->returned[(j-1)&MASK];
    if (n+1>=v->delay.age) b=0;
    return (a+(delay-n)*(b-a))*(1.f/32767.f);
}

INLINE float run_voice(Quad *s,Voice *v,unsigned stamp,unsigned w,float input)
{
    v->gain=smooth(v->gain,v->gain_target,.0125f);
    v->left=smooth(v->left,v->pan_left,.0125f);
    v->right=smooth(v->right,v->pan_right,.0125f);
    v->feedback=smooth(v->feedback,v->fb_target,.008f);
    float returned=v->previous*v->feedback;
    v->returned[w]=to_pcm16(returned);
    float direct=input+returned;
    v->ratio=smooth(v->ratio,v->heads.inc,s->glide);
    int shifting=__builtin_fabsf(v->ratio-1.f)>1.e-5f || v->heads.inc!=1.f;
    v->pitch_mix=smooth(v->pitch_mix,shifting ? 1.f : 0.f,.016f);
    float signal=direct;
    if (shifting || v->pitch_mix>.0001f) {
        PitchHeads h=voice_heads(s,v,w);
        float a=pitch_read(&s->input,w,h.first);
        float b=pitch_read(&s->input,w,h.second);
        if (v->feedback>.0001f) {
            a+=return_read(v,w,h.first);
            b+=return_read(v,w,h.second);
        }
        signal=smooth(direct,smooth(b,a,h.gain),v->pitch_mix);
    } else {
        v->heads.step=v->heads.pending=0;
    }
    v->previous=clamp_unit(delay_tap(&v->delay,&v->tap,stamp,clamp_unit(signal)));
    return v->gain*v->previous;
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
            voice->delay.sum4=voice->delay.sum16=voice->delay.sum64=0.f;
            voice->heads.step=voice->heads.pending=0;
            voice->tap.fade=0;
            voice->tap.current=voice->tap.request;
        }
    }
    const int32_t *raw=active && s->tracking ? llfx_raw_input(port) : 0;
    if (s->tracking && !raw && (s->yin.filled || s->yin.samples)) { yin_reset(&s->yin); s->note=s->pending=s->misses=0; }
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
        int retune=!s->tick || (changed && !i) || (cold && !i);
        float left=0.f,right=0.f;
        for (unsigned mask=active; mask; mask&=mask-1) {
            Voice *v=&s->voice[__builtin_ctz(mask)];
            if (retune) update_voice(s,v);
            float wet=run_voice(s,v,stamp,w,input);
            left+=wet*v->left;
            right+=wet*v->right;
        }
        s->loop_fb=smooth(s->loop_fb,s->loop_target,.008f);
        if (s->loop_fb>.00001f) {
            // The previous output supplies the first frame of loop delay.
            unsigned request=s->loop_tap.request;
            s->loop_tap.request=request-1;
            float echo=delay_tap(&s->loop,&s->loop_tap,stamp,s->loop_previous);
            s->loop_tap.request=request;
            echo*=s->loop_fb;
            s->loop_previous=clamp_unit((left+right)*.5f+echo);
            left+=echo; right+=echo;
        } else {
            s->loop.age=0;
            s->loop.sum4=s->loop.sum16=s->loop.sum64=s->loop_previous=0.f;
            s->loop_tap.fade=0;
            s->loop_tap.current=s->loop_tap.request-1;
        }
        s->dry=smooth(s->dry,s->dry_target,.0125f);
        pcm[0]=pcm24(pcm[0]*s->dry+left*8388608.f);
        pcm[1]=pcm24(pcm[1]*s->dry+right*8388608.f);
        s->tick=s->tick+1==CONTROL_HOP ? 0 : s->tick+1;
        // A common multiple of every history length in input samples.
        s->clock=stamp+1==CLOCK_WRAP ? 0 : stamp+1;
        w=(w+1)&MASK;
    }
    s->input.write=w;
}
