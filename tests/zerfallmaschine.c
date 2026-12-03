// SPDX-License-Identifier: GPL-3.0-only
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../modules/pedal-effects/zerfallmaschine/zerfallmaschine.c"

enum { TEST_FRAMES=12000 };
static Zerfall a,b;
static int32_t source[2*TEST_FRAMES],left[2*TEST_FRAMES],right[2*TEST_FRAMES];
static const uint8_t defaults[16]={SUBTRACT,76,1,62,70,62,28,30,21,0,0,65,0};

static void render(Zerfall *s,const uint8_t *p,int32_t *pcm,unsigned n,unsigned chunk) {
    for (unsigned i=0;i<n;i+=chunk)
        llfx_process(s,p,pcm+2*i,n-i<chunk ? n-i : chunk);
}
static void cold(Zerfall *s,const uint8_t *p,int32_t *out,unsigned chunk) {
    memset(s,0,sizeof *s);
    memcpy(out,source,sizeof source);
    render(s,p,out,TEST_FRAMES,chunk);
}
static int32_t sample(Zerfall *s,const uint8_t *p,int32_t x) {
    int32_t v[2]={x,x};
    llfx_process(s,p,v,1);
    assert(v[0]==v[1]);
    return v[0];
}

static void partitions(void) {
    // Independent direct convolution vs the two-block-ahead late term;
    // tests alignment, bin order, scaling, phase and ring wrap together.
    LateFir f={0};
    float taps[MAX_N], past[2*MAX_N]={0};
    for (unsigned k=0;k<PART;++k)
        f.root[k]=(Complex){cos(TWOPI_F*k/HEAD),sin(TWOPI_F*k/HEAD)};
    f.active=PARTS;
    for (unsigned q=0;q<PARTS;++q) {
        for (unsigned j=0;j<PART;++j)
            taps[PART*q+j]=q<2 ? 0.f : .012f*(uniform(hash(q*PART+j))-.5f);
        for (unsigned k=0;k<UNIQUE;++k) {
            double re=0, im=0;
            for (unsigned j=0;j<PART;++j) {
                double phase=-6.283185307179586*k*j/HEAD;
                re+=cos(phase)*taps[q*PART+j]; im+=sin(phase)*taps[q*PART+j];
            }
            f.filter[q][k]=(Complex){re,im};
        }
    }
    float maxError=0;
    for (unsigned i=0;i<4096;++i) {
        unsigned pos=(0u-i)&(MAX_N-1);
        past[pos]=past[pos+MAX_N]=source[2*i]*(1.f/8388608);
        double expected=0;
        for (unsigned j=HEAD;j<MAX_N;++j) expected+=past[pos+j]*taps[j];
        maxError=maxf(maxError,fabs(lateSample(&f,past+pos)-expected));
    }
    printf("Late FIR vs double direct convolution, peak %.3g FS\n",maxError);
    assert(maxError<1.e-6f);
}

static void impulses(unsigned mode,unsigned res,unsigned reconstruction) {
    uint8_t p[16]; memcpy(p,defaults,sizeof p);
    p[0]=mode; p[mode==BANDGATE ? 10 : 2]=res; p[12]=reconstruction;
    memset(&a,0,sizeof a);
    // Warm on silence, then measure onset separately from filter ringing.
    for (unsigned i=0;i<6000;++i) assert(!sample(&a,p,0));
    int first=sample(&a,p,1000000);
    int last=0;
    for (int i=1;i<48000;++i) if (sample(&a,p,0)) last=i;
    assert(first!=0 && last<47999);
    if (mode!=BANDGATE) assert(last<MAX_N);
    printf("Impulse mode %u geometry %u route %u onset 0, first %d, last %d\n",
           mode,res,reconstruction,first,last);
}

static void matrix(void) {
    uint8_t p[16];
    int maxNeutral=0, maxResidual=0;
    for (unsigned mode=0;mode<=BANDGATE;++mode)
        for (unsigned res=0;res<(mode==BANDGATE ? 3u : 4u);++res)
            for (unsigned rec=0;rec<=(unsigned)(mode==BANDGATE);++rec) {
                memcpy(p,defaults,sizeof p); p[0]=mode;
                p[mode==BANDGATE ? 10 : 2]=res; p[12]=rec;
                impulses(mode,res,rec);
                cold(&a,p,left,8);
                for (unsigned dma=16;dma<=128;dma*=2) {
                    cold(&b,p,right,dma);
                    assert(!memcmp(left,right,sizeof left));
                }
                if (mode==SUBTRACT) {
                    p[0]=INVERSE; cold(&b,p,right,11);
                    for (int i=0;i<2*TEST_FRAMES;++i) {
                        int d=abs(left[i]+right[i]-source[i]);
                        if (d>maxResidual) maxResidual=d;
                    }
                    p[0]=mode;
                }
                if (mode==BANDGATE && !rec) continue;
                if (mode==BANDGATE) { p[1]=100; p[3]=p[11]=0; }
                else p[1]=0;
                cold(&a,p,left,13);
                for (int i=0;i<2*TEST_FRAMES;++i) {
                    int d=abs(left[i]-(mode==INVERSE ? 0 : source[i]));
                    if (d>maxNeutral) maxNeutral=d;
                }
            }
    printf("Neutral wet peak error %d PCM24; SUBTRACT + INVERSE peak error %d PCM24\n",maxNeutral,maxResidual);
    assert(maxNeutral==0 && maxResidual<=2);
}

static void bandResponse(void) {
    uint8_t p[16]; memcpy(p,defaults,sizeof p);
    p[0]=BANDGATE; p[1]=100; p[3]=p[11]=p[4]=p[6]=0;
    for (unsigned bnd=0;bnd<3;++bnd) {
        p[10]=bnd;
        for (unsigned h=0;h<3;++h) {
            double hz=h==0 ? 80 : h==1 ? 1000 : 6500;
            for (int shut=0;shut<=1;++shut) {
                double phase[2],db[2];
                for (int rec=0;rec<2;++rec) {
                    p[12]=rec; p[3]=100*shut;
                    memset(&a,0,sizeof a);
                    double co=0,si=0;
                    for (int i=0;i<33600;++i) {
                        double t=6.283185307179586*hz*i/48000;
                        int32_t y=sample(&a,p,lround(600000*sin(t)));
                        if (i>=9600) { si+=y*sin(t); co+=y*cos(t); }
                    }
                    db[rec]=20*log10(fmax(1.e-9,hypot(co,si)/(12000*600000.)));
                    phase[rec]=atan2(co,si)*(180/3.141592653589793);
                }
                printf("Band %u Hz %.0f %s add %+.2f dB %+.1f deg, sub %+.2f dB %+.1f deg\n",
                       p[10],hz,shut?"shut":"open",db[0],phase[0],db[1],phase[1]);
                if (!shut) assert(fabs(db[1])<.001 && fabs(phase[1])<.001);
                else assert(db[0]<-70);
            }
        }
    }
    // A band above its absolute threshold closes under either neighboring
    // competitor. A distant band has no influence. No special case for k=0.
    GateControls c={.memory=1,.threshold=.015f,.life=3};
    for (unsigned k=0;k<48;++k) {
        for (unsigned delta=1;delta<=3;++delta) {
            Bandgate gate={.ready=48,.count=48};
            gate.band[k].envelope=.1f;
            gate.band[k<24 ? k+delta : k-delta].envelope=.22f;
            c.competition=0;
            bandDecision(&gate,k,&c); assert(gate.band[k].gain>.9);
            c.competition=4.5f;
            for (int t=0;t<20;++t) bandDecision(&gate,k,&c);
            if (delta<=2) assert(gate.band[k].gain==0);
            else assert(gate.band[k].gain>.9);
        }
    }
}

static void transitions(void) {
    uint8_t p[16]; memcpy(p,defaults,sizeof p);
    p[2]=3; cold(&a,p,left,8);
    b=a; p[0]=BANDGATE;
    for (unsigned i=0;i<6000;++i) sample(&a,p,0);
    assert(!memcmp(&a.fft,&b.fft,sizeof a.fft));
    b=a; p[0]=RESYNTH;
    for (unsigned i=0;i<8000;++i) assert(sample(&a,p,0)==0);
    assert(!memcmp(&a.gate,&b.gate,sizeof a.gate));
    for (unsigned mode=0;mode<=BANDGATE;++mode) {
        p[0]=mode;
        for (int control=3;control<=7;++control) {
            if (mode==BANDGATE && control==7) continue;
            uint8_t q[16]; memcpy(q,p,sizeof q); q[control]=100;
            cold(&a,p,left,8); cold(&b,q,right,8);
            assert(memcmp(left+6000,right+6000,sizeof left-6000*sizeof *left));
        }
    }
    p[0]=BANDGATE; p[8]=0; p[9]=21;
    cold(&a,p,left,8); assert(!memcmp(left,source,sizeof left));
    p[9]=0; cold(&a,p,left,8);
    for (unsigned i=0;i<2*TEST_FRAMES;++i) assert(left[i]==0);
    memset(&a,0,sizeof a);
    p[0]=SUBTRACT; p[1]=0; p[8]=23;
    assert(abs(sample(&a,p,1000000)-1995262)<=2);
    assert(sample(&a,p,8388607)==8388607 && sample(&a,p,-8388608)==-8388608);
    int32_t opposed[2]={1000000,-1000000};
    llfx_process(&a,p,opposed,1);
    assert(!opposed[0] && !opposed[1]);
}

static void endurance(void) {
    uint8_t p[16]; memcpy(p,defaults,sizeof p);
    uint32_t rng=37;
    int32_t block[32];
    memset(&a,0,sizeof a);
    for (unsigned i=0;i<48000u*600u;i+=16) {
        if (i%48000==0) {
            unsigned second=i/48000;
            p[0]=second%6; p[2]=(second/6)%4; p[10]=(second/6)%3;
            p[12]=(second/18)%2; p[1]=95; p[6]=(second&1)*100;
        }
        for (unsigned j=0;j<32;++j) {
            rng=rng*1664525u+1013904223u;
            block[j]=(int)(rng>>8)-8388608;
        }
        llfx_process(&a,p,block,16);
        for (unsigned j=0;j<32;j+=2)
            assert(block[j]==block[j+1] && block[j]>=-8388608 && block[j]<=8388607);
        if (i%48000==0) {
            for (unsigned k=0;k<=MAX_N/2;++k) {
                const Bin *v=&a.fft.bins[k];
                assert(isfinite(v->floor) && isfinite(v->smooth.re) && isfinite(v->smooth.im));
            }
            for (unsigned k=0;k<a.gate.ready;++k)
                assert(isfinite(a.gate.band[k].y1) && isfinite(a.gate.band[k].envelope));
        }
    }
    puts("28,800,000 frames, changing modes, resolutions, parameters: finite");
}

static void checkHeader(const char *path) {
    FILE *file=fopen(path,"rb");
    assert(file);
    uint8_t h[64];
    assert(fread(h,1,sizeof h,file)==sizeof h);
    fclose(file);
    unsigned bytes=h[26]+(h[27]<<8)+(h[38]<<16);
    assert(!memcmp(h,"LLFX",4) && h[5]==1 && h[6]==4 && h[32]==13);
    assert((h[4]&63)==1 && h[33]==1 && !h[35] && !h[36] && !h[37]);
    assert(bytes==sizeof(Zerfall));
}

int main(int argc,char **argv) {
    assert(argc==2);
    checkHeader(argv[1]);
    for (unsigned i=0;i<TEST_FRAMES;++i) {
        double x=.10*sin(.041*i)+.055*cos(.117*i)+.065*(uniform(hash(i))-.5f);
        source[2*i]=source[2*i+1]=lround(8388608*x);
    }
    printf("State %zu bytes\n",sizeof(Zerfall));
    partitions(); matrix(); bandResponse(); transitions(); endurance();
    return 0;
}
