// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "pitch.h"
#define INLINE static inline
#include "../../ettorebox/math.h"
#undef INLINE

typedef struct {
    unsigned ms, clock, last_good, started, votes, strike, attack_at, confirmed_at;
    unsigned quiet, attack_pending, sounding, recognized, fresh;
    int candidate;
    float peak, energy_sum, rms, level, slow, floor, reference, attack, slope, pitch, confidence;
    unsigned velocity;
} NoteEngine;

static void reset_note(NoteEngine *n)
{
    volatile uint8_t *bytes=(volatile uint8_t *)n;
    for (unsigned i=0;i<sizeof *n;++i) bytes[i]=0;
}

static unsigned dynamics(NoteEngine *n,int enabled,int articulated)
{
    if (!enabled) return 100;
    float amplitude=articulated ? larger(n->attack,n->rms) : n->rms;
    float rise=articulated ? n->slope : larger(0,n->level-n->slow);
    float strength=(amplitude+.7f*rise)/larger(.025f,n->reference);
    return 1+(unsigned)(126.f*strength/(strength+.42f));
}

// All amplitude information here is taken from the physical input before
// detector filtering and hysteresis. One envelope observation per millisecond.
static void envelope(NoteEngine *n,PitchDetector *d,float x,unsigned sensitivity,int bass)
{
    n->peak=larger(n->peak,absv(x));
    n->energy_sum+=x*x;
    if (++n->clock!=48) return;
    n->clock=0;
    ++n->ms;
    float instant=n->peak, old=n->level;
    float energy=eb_sqrtf(n->energy_sum*(1.f/48.f));
    n->rms=larger(energy,n->rms*.92f);
    n->energy_sum=n->peak=0;
    n->level=larger(instant,old*(bass ? .93f : .90f));
    n->slow+=.035f*(n->level-n->slow);
    if (!n->reference) n->reference=.15f;
    if (!n->recognized) n->floor+= (instant<n->floor ? .035f : .0005f)*
        (smaller(instant,.015f)-n->floor);
    n->reference+=(energy>n->reference ? .003f : .000022f)*(energy-n->reference);
    float threshold=(.00038f+.007f*(100-sensitivity)*.01f)+n->floor*(3.f-.014f*sensitivity);
    int onset=n->level>threshold && (!n->sounding ||
        (n->ms-n->attack_at>60 && (!n->recognized || n->ms-n->confirmed_at>30) &&
         instant>larger(n->slow*1.95f,old*1.35f)));
    if (onset) {
        n->attack_at=n->ms;
        n->attack=energy;
        n->slope=larger(0,instant-old);
        n->attack_pending=1;
        n->votes=0;
        n->fresh=0;
        if (!n->sounding) forget_pitch(d);
        else { d->valid=0; d->count=d->cursor=0; }
        n->sounding=1;
    }
    if (n->ms-n->attack_at<18) n->attack=larger(n->attack,energy);
    if (instant<threshold*.32f || (n->recognized && instant<.045f*n->slow))
        ++n->quiet;
    else n->quiet=0;
    unsigned timeout=bass ? 90 : 58;
    if (n->quiet>=(unsigned)(bass ? 9 : 6) ||
        (n->recognized && n->ms-n->last_good>timeout)) {
        n->recognized=n->fresh=n->votes=0;
        n->confidence=0;
        if (n->quiet>=(unsigned)(bass ? 9 : 6)) n->sounding=0;
    }
}

static void observe(NoteEngine *n,Pitch p,unsigned response,int dynamic)
{
    n->confidence=n->sounding ? larger(0,p.confidence) : 0;
    float min_score=response==0 ? .78f : response==1 ? .84f : .90f;
    if (!n->sounding || !p.period || p.confidence<min_score) {
        n->votes=0;
        n->started=n->ms;
        return;
    }
    float pitch=69.f+(12.f*LOG2E_F)*eb_logf((DET_RATE/440.f)/p.period);
    int key=(int)(pitch+.5f);
    if (n->recognized && absv(pitch-n->recognized)<.68f) key=n->recognized;
    int changed=key!=(int)n->recognized;
    if (key!=n->candidate) {
        n->candidate=key;
        n->votes=0;
        n->started=n->ms;
    }
    ++n->votes;
    // A very clean fast prediction already has a full BACF verification.
    // Wide jumps and Clean require corroboration from later independent edges.
    unsigned need=response==2 ? 3 : response==1 || p.confidence<.94f ? 2 : 1;
    if (!n->recognized && response && absv(pitch-key)>.36f) need+=3;
    if (n->recognized && absv(key-(int)n->recognized)>6) ++need;
    if ((changed || n->attack_pending) && (n->votes<need ||
        (response==2 && n->ms-n->started<5))) {
        n->fresh=0;
        return;
    }
    n->last_good=n->ms;
    n->fresh=1;
    if (changed || n->attack_pending) {
        n->confirmed_at=n->ms;
        n->velocity=dynamics(n,dynamic,n->attack_pending);
        n->pitch=pitch;
        if (n->attack_pending || !n->recognized) ++n->strike;
        n->attack_pending=0;
    } else n->pitch+=.65f*(pitch-n->pitch);
    n->recognized=key;
}
