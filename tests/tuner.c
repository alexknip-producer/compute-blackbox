// SPDX-License-Identifier: GPL-3.0-only
#define _POSIX_C_SOURCE 200809L
#include "tuner.h"
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>

#ifdef TUNE_BASELINE
static int tuner_ready(const Tuner *t) { return t->count == TUNE_WINDOW; }
enum { TUNE_BASS_WINDOW = TUNE_WINDOW };
#endif

typedef struct {
    double hz, fundamental, second, third, decay, noise;
} Signal;
typedef struct { unsigned samples, calls; } Result;
static uint64_t peak_ns;
static uint32_t rng=12345;

static uint64_t clock_ns(void)
{
    struct timespec time;
    assert(clock_gettime(CLOCK_THREAD_CPUTIME_ID, &time)==0);
    return 1000000000ull*time.tv_sec+time.tv_nsec;
}

static Result detect(Tuner *t, Signal s, unsigned frames)
{
    Result result={0};
    for (unsigned i=0; i<TUNE_BASS_WINDOW*4; i+=frames) {
        int32_t block[32]={0};
        for (unsigned j=0; j<frames; ++j) {
            double at=(i+j)/48000., phase=6.28318530718*s.hz*at+.7;
            rng=1664525u*rng+1013904223u;
            double noise=2.*(rng>>8)/16777216.-1.;
            double voice=s.fundamental*sin(phase)+s.second*sin(2*phase+.3)+s.third*sin(3*phase-1.1);
            block[2*j+1]=(int32_t)(500000*(exp(-s.decay*at)*voice+s.noise*noise));
        }
        tuner_tap(t,block,frames);
        while (tuner_ready(t)) {
            ++result.calls;
            uint64_t start=clock_ns();
            int done=tuner_service(t);
            uint64_t elapsed=clock_ns()-start;
            if (elapsed>peak_ns) peak_ns=elapsed;
            if (done) {
                result.samples=(i+frames)/4;
                return result;
            }
        }
    }
    assert(!"analysis did not finish");
    return result;
}

static double note_error(const Tuner *t,double hz)
{
    double ref=(TUNE_A4_DEFAULT+t->reference_offset)*exp2((t->note-69+t->cents/100.)/12);
    return 1200*log2(ref/hz);
}
static void expect(Tuner *t,double hz,double cents)
{
    if (t->note<0 || fabs(note_error(t,hz))>cents+1e-6) {
        fprintf(stderr,"%.3f Hz: note %d %+d cents (error %.2f)\n",hz,t->note,t->cents,note_error(t,hz));
        abort();
    }
}

int main(void)
{
    Tuner tuner={.note=-1};
#ifndef TUNE_BASELINE
    for (int ref=TUNE_A4_MIN;ref<=TUNE_A4_MAX;++ref) {
        tuner.reference_offset=ref-TUNE_A4_DEFAULT;
        for (int note=28;note<=88;++note)
            for (int cents=-30;cents<=30;cents+=30) {
                double hz=ref*exp2((note-69+cents/100.)/12);
                detect(&tuner,(Signal){hz,1,.6,0,0,0},16);
                expect(&tuner,hz,3);
            }
    }
    tuner.reference_offset=0;
#endif
    peak_ns=0;
    const double pitch[]={82.406889,110,146.832384,195.997718,246.941651,329.627557,440};
    for (unsigned i=0;i<sizeof pitch/sizeof *pitch;++i) {
        Result r=detect(&tuner,(Signal){pitch[i],1,.6,0,0,0},16);
        expect(&tuner,pitch[i],3);
        assert(r.samples==TUNE_WINDOW);
        printf("%.2f Hz: %u samples, %u foreground calls\n",pitch[i],r.samples,r.calls);
    }
    printf("guitar max host slice %llu ns, Tuner %zu bytes\n",(unsigned long long)peak_ns,sizeof tuner);
    peak_ns=0;
    Result low=detect(&tuner,(Signal){20,1,0,0,0,0},8);
    printf("20 Hz: %u samples, %u foreground calls, note %d\n",low.samples,low.calls,tuner.note);
#ifndef TUNE_BASELINE
    assert(low.samples==TUNE_BASS_WINDOW);
    expect(&tuner,20,3);
    const double bass[]={20,23.12465,27.5,30.86771,41.20344,55,73.41619,97.99886,130.81278};
    for (unsigned i=0;i<sizeof bass/sizeof *bass;++i) {
        double hz=bass[i];
        detect(&tuner,(Signal){hz,1,0,0,0,0},8);
        expect(&tuner,hz,3);
        detect(&tuner,(Signal){hz,.12,1,.06,.15,.01},16);
        expect(&tuner,hz,3);
        detect(&tuner,(Signal){hz,.12,.06,1,.15,.01},8);
        expect(&tuner,hz,3);
    }
    for (double hz=20;hz<1500;hz*=1.027) {
        detect(&tuner,(Signal){hz,1,0,0,0,0},8);
        expect(&tuner,hz,3);
    }
    detect(&tuner,(Signal){1500,1,0,0,0,0},16);
    expect(&tuner,1500,3);
    detect(&tuner,(Signal){30.86771,1,.4,.15,4,.02},8);
    expect(&tuner,30.86771,5);
    detect(&tuner,(Signal){329.627557,1,.4,0,4,.02},16);
    expect(&tuner,329.627557,5);
    detect(&tuner,(Signal){23.12465,1,0,0,2,.03},8);
    expect(&tuner,23.12465,5);
    detect(&tuner,(Signal){.noise=.8},16);
    assert(tuner.note==-1);
#endif
    detect(&tuner,(Signal){0},16);
    assert(tuner.note==-1);
    printf("bass and rest max host slice %llu ns\n",(unsigned long long)peak_ns);
    puts("PASS chromatic tuner, A4 calibration, harmonics and input transitions");
}
