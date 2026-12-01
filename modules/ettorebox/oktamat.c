// SPDX-License-Identifier: GPL-3.0-or-later
// Divider, envelope and rectifier adapted from OCTAVER. See README.md.
#include "dsp.h"

enum { DRY, OCT1, OCT2, UP, TONE, FLOOR, BELOW };
enum { CUT, UNISON, DRIVE };
enum { BASS, LOW, LOW_MID, MID, WIDE, BANDS, MIN_PERIOD=32, MAX_PERIOD=2000 };

typedef struct {
    px_bq lowpass[2];
    float level;
} Detector;

typedef struct {
    Detector band[BANDS];
    float dc, envelope, tone_a, tone_b, wet_dc, upper_dc;
    float dry, oct1, oct2, up, tone, substitute;
    float fade, gate, unison, drive;
    unsigned clock, edge, accepted, candidate, period, floor_period, falling;
    int divider, divider2;
    uint8_t initialized, last[7], selected, armed, positive, below;
    uint8_t pending_band, band_age, seen_edge;
} px_engine;

_Static_assert(sizeof(px_engine)==416,"OKTAMAT state budget");

INLINE void detector_init(Detector *b,float hz)
{
    bq_lowpass(&b->lowpass[0],48000.f,hz,.5411961f);
    bq_lowpass(&b->lowpass[1],48000.f,hz,1.306563f);
}

INLINE void initialize(px_engine *e, const uint8_t *q)
{
    (void)q;
    detector_init(&e->band[BASS],36.f);
    detector_init(&e->band[LOW],78.f);
    detector_init(&e->band[LOW_MID],165.f);
    detector_init(&e->band[MID],345.f);
    detector_init(&e->band[WIDE],880.f);
    e->selected=e->pending_band=WIDE;
    e->divider=e->divider2=1;
}

INLINE void configure(px_engine *e, const uint8_t *q)
{
    e->dry=f01(q[DRY]);
    e->oct1=f01(q[OCT1]);
    e->oct2=f01(q[OCT2]);
    e->up=2.f*f01(q[UP]);
    e->tone=.01945f+.0775f*f01(q[TONE]);
    e->substitute=2.5f*(e->oct1+e->oct2*(1.f-e->oct1));
    // Include the named note by placing the boundary half a semitone below it.
    unsigned floor=q[FLOOR];
    e->floor_period=floor && floor<=30
        ? (unsigned)(1600.72f*eb_expf(-.057762265f*(float)(floor-1))+.5f) : 0;
}

INLINE float detector_run(Detector *b,float x)
{
    x=bq_run(&b->lowpass[1],bq_run(&b->lowpass[0],x));
    b->level+=(px_abs(x)-b->level)*.0021f;
    return x;
}

INLINE int near_period(unsigned a,unsigned b,unsigned tolerance)
{
    unsigned gap=a>b ? a-b : b-a;
    return gap*tolerance<=b;
}

INLINE void rising_edge(px_engine *e)
{
    unsigned interval=e->clock-e->edge;
    if (!e->seen_edge) {
        e->seen_edge=1;
        e->edge=e->clock;
        return;
    }
    if (interval<MIN_PERIOD) return;
    unsigned elapsed=e->clock-e->accepted;
    e->edge=e->clock;
    unsigned low_time=e->clock-e->falling;
    int clean_bass=e->selected==BASS && interval>=920 &&
        low_time*3>=interval && low_time*3<=2*interval;
    if (interval<=MAX_PERIOD && !e->period && clean_bass) {
        // A complete, balanced cycle through the narrowest filter can
        // open the gate one cycle earlier on low bass notes.
        e->period=interval;
    } else if (interval<=MAX_PERIOD && e->candidate && near_period(interval,e->candidate,5) &&
        (!e->period || !near_period(interval,e->period,5))) {
        // Two consecutive intervals agree. This also admits a new note
        // when the old rejection window is still active.
        e->period=(interval+e->candidate)/2;
    } else if (e->period && near_period(elapsed,e->period,4)) {
        e->period=(e->period+3*elapsed+2)/4;
    } else {
        e->candidate=interval<=MAX_PERIOD ? interval : 0;
        return;
    }
    e->candidate=interval;
    e->accepted=e->clock;
    e->divider=-e->divider;
    if (e->divider>0) e->divider2=-e->divider2;
}

INLINE void track(px_engine *e,float bass,float low,float low_mid,float mid,float wide)
{
    // At low pitches the narrow paths reject secondary peaks. A strong
    // higher note can take over without waiting for the old period to expire.
    float broad=e->band[WIDE].level;
    unsigned next=WIDE;
    if (e->band[BASS].level>broad*(e->selected==BASS ? .015f : .025f)) next=BASS;
    else if (e->band[LOW].level>broad*(e->selected==LOW ? .017f : .028f)) next=LOW;
    else if (e->band[LOW_MID].level>broad*(e->selected==LOW_MID ? .022f : .035f)) next=LOW_MID;
    else if (e->band[MID].level>broad*(e->selected==MID ? .028f : .044f)) next=MID;
    if (next!=e->pending_band) {e->band_age=0; e->pending_band=next;}
    if (next!=e->selected && ++e->band_age>=144) {
        e->selected=next;
        e->armed=e->seen_edge=e->candidate=0;
    }

    float signal=e->selected==BASS ? bass : e->selected==LOW ? low : e->selected==LOW_MID ? low_mid : e->selected==MID ? mid : wide;
    float threshold=.24f*e->band[e->selected].level+.00018f;
    if (signal<-threshold && !e->armed) {
        e->falling=e->clock;
        e->armed=1;
        e->positive=0;
    }
    else if (signal>threshold && e->armed) {
        e->armed=0;
        e->positive=1;
        rising_edge(e);
    }
    unsigned age=e->clock-e->accepted;
    if (e->period && age>2*e->period) e->period=0;
    float target=e->period && broad>.00045f && age<=e->period+e->period/2 ? 1.f : 0.f;
    e->gate+=(target-e->gate)*.008f;
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    (void)side;
    float x_dry=x;
    ++e->clock;
    e->dc+=(x-e->dc)*.00131f;
    x-=e->dc;
    float wide=detector_run(&e->band[WIDE],x);
    float mid=detector_run(&e->band[MID],x);
    float low_mid=detector_run(&e->band[LOW_MID],x);
    float low=detector_run(&e->band[LOW],x);
    float bass=detector_run(&e->band[BASS],x);
    track(e,bass,low,low_mid,mid,wide);

    float a=px_abs(x);
    e->envelope+=(a-e->envelope)*(a>e->envelope ? .0042f : .00083f);
    unsigned margin=e->floor_period>>6;
    if (!e->floor_period) e->below=0;
    else if (e->period) {
        if (e->period>e->floor_period+margin) e->below=1;
        else if (e->period+margin<e->floor_period) e->below=0;
    }
    // A linear 5 ms crossfade keeps the full signal across the boundary.
    const float step=1.f/240.f;
    if (e->below) e->fade=e->fade<1.f-step ? e->fade+step : 1.f;
    else e->fade=e->fade>step ? e->fade-step : 0.f;

    float env=e->envelope*e->gate;
    float sub=env*2.5f*(e->oct1*e->divider+e->oct2*e->divider2);
    // Keep source changes smooth when turning BELOW while the floor is active.
    e->unison+=((e->last[BELOW]==UNISON ? 1.f : 0.f)-e->unison)*.01f;
    e->drive+=((e->last[BELOW]==DRIVE ? 1.f : 0.f)-e->drive)*.01f;
    float shaped=wide;
    if (shaped>1.f) shaped=1.f;
    if (shaped<-1.f) shaped=-1.f;
    shaped*=1.5f-.5f*shaped*shaped;
    float replacement=e->substitute*(e->unison*env*(e->positive ? 1.f : -1.f)+e->drive*.72f*e->gate*shaped);
    float lower=sub+e->fade*(replacement-sub);
    e->wet_dc+=(lower-e->wet_dc)*.00052f;
    e->tone_a+=(lower-e->wet_dc-e->tone_a)*e->tone;
    e->tone_b+=(e->tone_a-e->tone_b)*e->tone;

    float upper=px_abs(wide);
    e->upper_dc+=(upper-e->upper_dc)*.0052f;
    return e->dry*x_dry+e->tone_b+e->up*(upper-e->upper_dc);
}

#define CONTROL_COUNT 7
#define INITIALIZE initialize
#define OUTPUT_GAIN 1.f
#define DRY_SIDE_GAIN e->dry
#include "process.h"
