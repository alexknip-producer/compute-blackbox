// SPDX-License-Identifier: GPL-3.0-only
// Edge-pair prediction, sub-sample timing and bitstream autocorrelation,
// adapted from Joel de Guzman's Cycfi Q. See LICENSE-Cycfi.txt.
#pragma once
#include <stdint.h>
#ifndef TRACK_DIV
#define TRACK_DIV 4
#endif
enum { DET_RATE=48000/TRACK_DIV, HISTORY=2048, EDGE_COUNT=24 };
typedef struct { uint32_t index; float fraction; } Edge;
typedef struct { float period, confidence; } Pitch;
typedef struct {
    uint32_t bits[HISTORY/32], tick, valid, last_scan;
    int16_t shape[HISTORY/2];
    Edge edges[EDGE_COUNT];
    unsigned next, count, anchor, cursor, candidates, decimation;
    float dc, low1, low2, low3, last, peak;
    int positive;
    Pitch best;
} PitchDetector;

static inline float absv(float x) { return x<0 ? -x : x; }
static inline float larger(float a,float b) { return a>b ? a : b; }
static inline float smaller(float a,float b) { return a<b ? a : b; }

static void forget_pitch(PitchDetector *d)
{
    d->valid=d->count=d->candidates=d->cursor=0;
    d->best=(Pitch){0};
}

static unsigned edge_back(unsigned index,unsigned distance)
{
    return index>=distance ? index-distance : index+EDGE_COUNT-distance;
}

static uint32_t bit_window(const PitchDetector *d,uint32_t start)
{
    unsigned i=(start&(HISTORY-1))>>5, shift=start&31;
    uint32_t a=d->bits[i]>>shift;
    return shift ? a|(d->bits[(i+1)%(HISTORY/32)]<<(32-shift)) : a;
}

static unsigned different_bits(uint32_t x)
{
    // Fixed-cost SWAR population count, including on cores without POPCNT.
    x-=((x>>1)&0x55555555u);
    x=(x&0x33333333u)+((x>>2)&0x33333333u);
    x=(x+(x>>4))&0x0f0f0f0fu;
    return (x*0x01010101u)>>24;
}

static float periodicity(const PitchDetector *d,uint32_t end,float period,unsigned width)
{
    unsigned lag=(unsigned)(period+.5f);
    unsigned mismatch=0;
    uint32_t begin=end-width;
    for (unsigned j=0;j<width;j+=32)
        mismatch+=different_bits(bit_window(d,begin+j)^bit_window(d,begin+j-lag));
    // Sign correlation alone can confuse unequal alternating pulses. Compare
    // sparse amplitude samples as a second check on a summed pickup.
    float error=0, energy=0;
    unsigned half=(unsigned)(period*.5f);
    float frac=period*.5f-half;
    unsigned stride=width/8+1;
    for (unsigned j=stride/2;j<width;j+=stride) {
        unsigned k=((begin+j)&(HISTORY-1))/2;
        float a=d->shape[k];
        unsigned h=(k-half)&(HISTORY/2-1);
        float b=d->shape[h]+frac*(d->shape[(h-1)&(HISTORY/2-1)]-d->shape[h]);
        error+=absv(a-b);
        energy+=absv(a)+absv(b);
    }
    // A one-bit waveform has an integer-sample quantization error at
    // transitions. Discount half a sample per edge at high frequencies.
    float bit_error=larger(0,(float)mismatch/width-.7f/period);
    return 1.f-.90f*bit_error-.50f*error/(energy+1.f);
}

// One candidate per decimated sample. Bound even the B0 search; a high
// note in the bass profile can finish after the same two cycles as guitar.
static int detect(PitchDetector *d,float sample,int bass,Pitch *result)
{
    d->dc+=(bass ? .0019f : .0041f)*(sample-d->dc);
    float cutoff=bass ? .067f : .165f;
    d->low1+=cutoff*(sample-d->dc-d->low1);
    d->low2+=cutoff*(d->low1-d->low2);
    d->low3+=cutoff*(d->low2-d->low3);
    if (++d->decimation<TRACK_DIV) return 0;
    d->decimation=0;
    float x=d->low3;
    uint32_t t=++d->tick;
    if (d->valid<HISTORY) ++d->valid;
    d->peak=larger(absv(x),d->peak*(1.f-24.f/DET_RATE));
    float hyst=larger(.000045f,d->peak*.045f);
    unsigned at=t&(HISTORY-1);
    if (!(at&1)) d->shape[at/2]=(int16_t)(smaller(1,larger(-1,x))*32760.f);
    if (!d->positive && x>hyst) {
        d->positive=1;
        unsigned index=d->next;
        d->edges[index]=(Edge){t,smaller(1.f,larger(0,(x-hyst)/larger(x-d->last,1.e-9f)))};
        if (++d->next==EDGE_COUNT) d->next=0;
        if (d->count<EDGE_COUNT) ++d->count;
    } else if (x < -hyst) d->positive=0;
    uint32_t mask=1u<<(at&31);
    if (d->positive) d->bits[at>>5]|=mask;
    else d->bits[at>>5]&=~mask;
    d->last=x;
    if (!d->cursor && d->count>=2 && t-d->last_scan>=DET_RATE/400) {
        d->last_scan=t;
        d->anchor=edge_back(d->next,1);
        d->cursor=1;
        d->candidates=d->count-1;
        if (d->candidates>12) d->candidates=12;
        d->best=(Pitch){0};
    }
    if (!d->cursor) return 0;
    Edge head=d->edges[d->anchor], other=d->edges[edge_back(d->anchor,d->cursor)];
    float period=(float)(head.index-other.index)+other.fraction-head.fraction;
    if (period>DET_RATE/(bass ? 23.f : 48.f)) d->cursor=d->candidates;
    else if (period>=DET_RATE/(bass ? 1450.f : 1650.f)) {
        unsigned lag=(unsigned)(period+.5f);
        unsigned width=(lag+31)&~31u;
        if (t-head.index>lag+DET_RATE/160) d->cursor=d->candidates;
        if (lag+width+t-d->last_scan<=d->valid && t-head.index<lag+DET_RATE/160) {
            float score=periodicity(d,d->last_scan,period,width);
            // Prefer the first period when a longer integer multiple fits
            // nearly as well. A materially better longer fit can replace it.
            if (score>d->best.confidence+(d->best.period ? .075f : 0.f))
                d->best=(Pitch){period,score};
        }
    }
    if (++d->cursor<=d->candidates) return 0;
    d->cursor=0;
    *result=d->best;
    return 1;
}
