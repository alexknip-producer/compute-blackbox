// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdint.h>

// One zero-initialized line. Times are in 48 kHz frames. For a feedback loop,
// call read before computing the new input, then write once on the same frame.
enum { MRD_CAPACITY=12001, MRD_MAX=48000, MRD_FADE=240, MRD_MIRROR=24 };
typedef struct {
    int16_t pcm[MRD_CAPACITY+MRD_MIRROR];
    float down[2][64];
    unsigned cursor, age, clock;
    unsigned current, target, request;
    unsigned shift, requested_shift, switching, fade, reset_history;
} LlfxMultirateDelay;

typedef struct { float past, direct; } LlfxDelayTap;
#define MRD_INLINE static inline __attribute__((always_inline))

MRD_INLINE unsigned llfx_delay_shift(unsigned frames,unsigned previous)
{
    if (frames>24000 || (previous==2 && frames>23520)) return 2;
    if (frames>12000 || (previous && frames>11760)) return 1;
    return 0;
}

MRD_INLINE void llfx_delay_time(LlfxMultirateDelay *d,unsigned frames)
{
    d->request=frames>MRD_MAX ? MRD_MAX : frames;
    d->requested_shift=llfx_delay_shift(d->request,d->requested_shift);
    if (!d->age) {
        d->current=d->request;
        d->shift=d->requested_shift;
    }
}

MRD_INLINE void llfx_delay_discard(LlfxMultirateDelay *d)
{
    if (d->age) d->reset_history=1;
    d->clock=d->cursor=d->age=d->fade=0;
    d->shift=d->requested_shift;
    d->current=d->request;
}

// 31-tap linear-phase halfband. Remez pass/stop edges 0.20/0.30 Fs,
// alternate taps zero, center 1/2, each polyphase branch normalized for DC.
#define MRD_ODD(a,b,c,d,e,f,g,h) \
    ((a)*-.00210992f+(b)*.00465905f-(c)*.00944722f+(d)*.01725110f \
     -(e)*.02985835f+(f)*.05166003f-(g)*.09868044f+(h)*.31652576f)

MRD_INLINE float mrd_decimate(float *ring,unsigned t,float x)
{
    unsigned i=t&31;
    ring[i]=ring[i+32]=x;
    if (t&1) return 0.f;
    const float *p=ring+i+32;
    return .5f*p[-15]+MRD_ODD(p[0]+p[-30],p[-2]+p[-28],p[-4]+p[-26],
        p[-6]+p[-24],p[-8]+p[-22],p[-10]+p[-20],p[-12]+p[-18],p[-14]+p[-16]);
}

// Quarter-sample branch of two cascaded 2x interpolators. These constants
// are 4*(h * upsample2(h))[45 + 4*m - 1], m=-11..11. The other quarter
// phase is its reflection. Integer and half phases collapse to one stage.
MRD_INLINE float mrd_quarter(const int16_t *p,int step)
{
    // Q15 taps sum to 32768. Their absolute sum is below 65536,
    // so the full PCM16 input range fits a signed 32-bit accumulator.
    int32_t sum=p[-11*step] + p[-10*step] +5*p[-9*step] +16*p[-8*step]
               -124*p[-7*step] +256*p[-6*step] -508*p[-5*step] +880*p[-4*step]
               -1597*p[-3*step] +2778*p[-2*step] -5640*p[-step] +29542*p[0]
               +9723*p[step] -3822*p[2*step] +2094*p[3*step] -1248*p[4*step]
               +677*p[5*step] -363*p[6*step] +177*p[7*step] -67*p[8*step]
               -10*p[9*step] -2*p[10*step] -p[11*step];
    return sum*(1.f/32768.f);
}

static __attribute__((noinline)) LlfxDelayTap mrd_tap(const LlfxMultirateDelay *d,unsigned frames)
{
    // Even the longest synthesis kernel cannot reach the first write yet.
    if (frames>d->age+90) return (LlfxDelayTap){0,0};
    float gain=1.f;
    if (d->reset_history) {
        // Old PCM and filter samples can never reach a tap in the new epoch.
        // 90 frames cover both cascades' two-sided support at 4:1.
        unsigned start=frames+(frames ? 90 : 0);
        if (d->age<=start) return (LlfxDelayTap){0,0};
        if (d->age<start+MRD_FADE) gain=(d->age-start)*(1.f/MRD_FADE);
    }
    if (!frames) return (LlfxDelayTap){0,gain};
    unsigned factor=1u<<d->shift;
    // The decimator's group delay is 15 or 45 full-rate frames. Evaluating
    // the centered synthesis kernel directly in history removes its delay.
    unsigned distance=frames-15*(factor-1)-(d->clock&(factor-1));
    unsigned lag=distance>>d->shift, phase=distance&(factor-1);
    unsigned at=(d->cursor<lag ? d->cursor+MRD_CAPACITY : d->cursor)-lag;
    float sample=d->pcm[at];
    if (phase) {
        unsigned end=at+11;
        if (end>=MRD_CAPACITY) end-=MRD_CAPACITY;
        const int16_t *p=d->pcm+(end<MRD_MIRROR ? end+MRD_CAPACITY : end)-11;
        if (2*phase==factor) {
            int32_t sum=-69*(p[7]+p[-8]) +153*(p[6]+p[-7]) -310*(p[5]+p[-6])
                        +565*(p[4]+p[-5]) -978*(p[3]+p[-4]) +1693*(p[2]+p[-3])
                        -3234*(p[1]+p[-2]) +10372*(p[0]+p[-1]);
            sample=sum*(2.f/32768.f);
        } else sample=phase==1 ? mrd_quarter(p,-1) : mrd_quarter(p-1,1);
    }
    return (LlfxDelayTap){sample*(gain/16384.f),0};
}

// Read both parts before writing. A zero-time tap is a coefficient of the
// current input, which lets feedback callers explicitly avoid a unit loop.
static inline LlfxDelayTap llfx_delay_read(LlfxMultirateDelay *d)
{
    if (d->fade==MRD_FADE+1) {
        if (d->switching) llfx_delay_discard(d);
        else { d->current=d->target; d->fade=0; }
    }
    if (!d->fade && (d->request!=d->current || d->shift!=d->requested_shift)) {
        d->target=d->request;
        d->switching=d->shift!=d->requested_shift;
        d->fade=1;
    }
    LlfxDelayTap a=mrd_tap(d,d->current);
    if (!d->fade) return a;
    LlfxDelayTap b=d->switching ? (LlfxDelayTap){0,0} : mrd_tap(d,d->target);
    float t=d->fade++*(1.f/MRD_FADE);
    return (LlfxDelayTap){a.past+(b.past-a.past)*t,a.direct+(b.direct-a.direct)*t};
}

static inline void llfx_delay_write(LlfxMultirateDelay *d,float x)
{
    // A cold zero-filled line needs no filter work until its first signal.
    if (!d->age && !d->reset_history && x==0.f) return;
    unsigned shift=d->shift, t=d->clock++, mask=(1u<<shift)-1;
    if (shift) {
        x=mrd_decimate(d->down[0],t,x);
        if (shift==2 && !(t&1)) x=mrd_decimate(d->down[1],t>>1,x);
    }
    if (!(t&mask)) {
        float scaled=x*16384.f;
        int16_t sample=(int16_t)(scaled>32767.f ? 32767.f : scaled< -32768.f ? -32768.f : scaled);
        d->pcm[d->cursor]=sample;
        if (d->cursor<MRD_MIRROR) d->pcm[d->cursor+MRD_CAPACITY]=sample;
    }
    if ((t&mask)==mask && ++d->cursor==MRD_CAPACITY) d->cursor=0;
    if (d->age<MRD_MAX+90+MRD_FADE) ++d->age;
}
#undef MRD_ODD
#undef MRD_INLINE
