// SPDX-License-Identifier: GPL-3.0-only
// Uniform 32-tap partitions after a 64-tap direct head. While playing block t
// we know all input needed for the LATE contribution to block t+1. The two
// scratch rows contain only that contribution; no complete output is queued.
#pragma once
enum { PART=32, HEAD=2*PART, PARTS=MAX_N/PART, UNIQUE=PART+1 };
typedef struct {
    Complex input[PARTS][UNIQUE], filter[PARTS][UNIQUE], root[PART];
    Complex audio[HEAD], building[HEAD];
    float late[2][PART];
    unsigned phase, bank, newest, valid, active, partition, rootCount;
} LateFir;

INLINE void smallStage(Complex *x,const Complex *roots,unsigned half,int inverse,
                       unsigned first,unsigned count) {
    unsigned stride=PART/half;
    for (unsigned j=first;j<first+count;++j) {
        unsigned offset=j&(half-1), a=2*j-offset, b=a+half;
        Complex u=x[a], v=x[b], w=roots[offset*stride];
        if (inverse) v=product(v,w);
        Complex diff={u.re-v.re,u.im-v.im};
        x[a]=(Complex){u.re+v.re,u.im+v.im};
        if (!inverse) { w.im=-w.im; diff=product(diff,w); }
        x[b]=diff;
    }
}

INLINE float lateSample(LateFir *f,const float *past) {
    unsigned phase=f->phase;
    float tail=f->late[f->bank][phase];
    if (phase<2) {
        for (unsigned i=phase*PART;i<(phase+1)*PART;++i)
            f->audio[i]=(Complex){past[phase+HEAD-i],0.f};
    } else if (phase<8) {
        smallStage(f->audio,f->root,PART>>(phase-2),0,0,PART);
    }
    if (phase==8) {
        f->newest=(f->newest+1)&(PARTS-1);
        for (unsigned k=0;k<UNIQUE;++k)
            f->input[f->newest][k]=f->audio[reversed(k,10)];
        if (f->valid<PARTS) ++f->valid;
    }
    if (phase>=8 && phase<24) {
        unsigned first=(phase-8)*2, stop=phase==23 ? UNIQUE : first+2;
        unsigned limit=f->active<2+f->valid ? f->active : 2+f->valid;
        for (unsigned k=first;k<stop;++k) {
            Complex sum={0,0};
            for (unsigned q=2;q<limit;++q) {
                Complex v=product(f->filter[q][k],f->input[(f->newest+2-q)&(PARTS-1)][k]);
                sum.re+=v.re; sum.im+=v.im;
            }
            f->audio[reversed(k,10)]=sum;
            if (k && k<PART)
                f->audio[reversed(HEAD-k,10)]=(Complex){sum.re,-sum.im};
        }
    } else if (phase>=24 && phase<30) {
        smallStage(f->audio,f->root,1u<<(phase-24),1,0,PART);
    } else if (phase>=30) {
        unsigned first=(phase-30)*16;
        for (unsigned i=first;i<first+16;++i)
            f->late[1-f->bank][i]=f->audio[PART+i].re*(1.f/HEAD);
    }
    f->phase=(phase+1)&(PART-1);
    if (!f->phase) f->bank^=1;
    return tail;
}
