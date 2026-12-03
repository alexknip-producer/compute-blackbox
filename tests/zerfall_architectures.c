// SPDX-License-Identifier: GPL-3.0-only
// One frozen conjugate-symmetric mask shared by three causal audio-rate paths.
// cc -O2 tests/zerfall_architectures.c -lm -o /tmp/z-compare
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

typedef struct { float re, im; } Pair;
enum { MAX = 1024, FRAMES = 48000 };
static Pair roots[MAX], bins[MAX], anchor[MAX], mask[MAX];
static float history[MAX * 2], kernel[MAX], source[FRAMES], reference[FRAMES];
static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

static void compare(int n, int neutral, int path) {
    const float pole = expf(-2.f/n);
    for (int k=0; k<n; ++k) {
        double angle = 6.283185307179586*k/n;
        roots[k] = (Pair){cos(angle), sin(angle)};
        bins[k] = anchor[k] = (Pair){0,0};
        history[k] = history[k+n] = 0;
        mask[k] = neutral ? (Pair){1,0} :
            (Pair){k%7==1 ? .85f : .07f, k && k<n/2 && k%5==1 ? .4f : 0};
    }
    // IDFT of the one-sided mask, with tap zero at the current sample.
    for (int j=0; j<n; ++j) {
        double sum=0;
        for (int k=0; k<=n/2; ++k) {
            Pair w=roots[(j*k)&(n-1)];
            sum += (k && k<n/2 ? 2 : 1)*(mask[k].re*w.re-mask[k].im*w.im);
        }
        kernel[j]=sum/n;
    }
    double start=now(), err=0, energy=0;
    float first=0, echo=0, peak=0;
    for (int i=0; i<FRAMES; ++i) {
        float x=source[i], sum=0;
        int pos=i&(n-1);
        float diff=x-history[pos];
        history[pos]=history[pos+n]=x;
        if (path==0) {
            for (int j=0; j<n; ++j) sum+=kernel[j]*history[n+pos-j];
        } else {
            for (int k=0; k<=n/2; ++k) {
                Pair v=bins[k], w=roots[(pos*k)&(n-1)];
                if (path==1) {
                    v.re+=diff*w.re; v.im-=diff*w.im;
                    anchor[k].re+=x*w.re; anchor[k].im-=x*w.im;
                    if (pos==n-1) { v=anchor[k]; anchor[k]=(Pair){0,0}; }
                    bins[k]=v;
                    v=(Pair){v.re*w.re-v.im*w.im, v.re*w.im+v.im*w.re};
                } else {
                    w=roots[k];
                    bins[k]=v=(Pair){x+pole*(v.re*w.re-v.im*w.im),
                                       pole*(v.re*w.im+v.im*w.re)};
                }
                sum+=(k && k<n/2 ? 2 : 1)*(mask[k].re*v.re-mask[k].im*v.im);
            }
            sum/=n;
        }
        if (!path) reference[i]=sum;
        float expected=neutral ? x : reference[i];
        double d=sum-expected; err+=d*d; energy+=expected*expected;
        if (fabs(d)>peak) peak=fabs(d);
        if (!i) first=sum;
        if (i==n) echo=sum;
    }
    printf("%4d %s %-9s %7.1f ns/frame, first % .6f, t=N % .6f, rel RMS %.3g, max err %.3g\n",
           n,neutral?"unity":"mask ",path==0?"causalFIR":path==1?"mSDFT":"resonator",
           (now()-start)*1e9/FRAMES,first,echo,sqrt(err/energy),peak);
    if (!isfinite(err) || (path<2 && peak>0.0001f)) exit(1);
}

int main(void) {
    source[0]=1;
    unsigned noise=7;
    for (int i=2048; i<FRAMES; ++i) {
        noise=1664525u*noise+1013904223u;
        source[i]=.4*sin(.031*i)+.1*((noise>>8)/8388608.-1.);
    }
    for (int n=128; n<=MAX; n*=2)
        for (int neutral=1; neutral>=0; --neutral)
            for (int path=0; path<3; ++path) compare(n,neutral,path);
}
