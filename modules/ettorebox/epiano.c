// SPDX-License-Identifier: GPL-3.0-only
// RHODES, EttoreBox beta 58 (steponme82 / OpenPocket contributors).
// Derived from engine/px_dsp.c: rh_log2, rh_sal, rh_out, rh_look,
// rh_block, syn_rhodes and rc_syn; engine/px_dsp.h: px_rh_t.
// https://github.com/steponme82/ettorebox/tree/09a2a57a07824149523abf05169043267180dadd
// LLFX port: independent state, 48 kHz, incremental analysis/selection.
#include "dsp.h"
enum { NB=65, NV=8, HIST=8, CONTROL_COUNT=5 };
enum { JOB_IDLE, JOB_BEFORE, JOB_PREP, JOB_OLD, JOB_MASK, JOB_SCAN, JOB_STRIKE, JOB_RELEASE };
typedef struct {
    float inc,ph,pt,tinc,att,d1,d2,k2,i1,i2,tamp,rel,va,vb,vc,g;
    int8_t m,on,live;
} Voice;
typedef struct {
    float c0[NB],c1[NB],c2[NB],freq[NB],invtd[NB];
    float z[NB][4],acc[2][NB],energy[NB],peak[NB],before[NB];
    float hist[HIST][NB],D[NB],D0[NB],q[NB];
    Voice voice[NV];
    px_bq aa;
    uint32_t struck_at[NB];
    float ref,flm,fx0,fx1,fx2,held,emax,flux,floor,dmax;
    float trem,lp,td0,bark,nl,invnl,bell,tdep,dry,dry_current;
    float init_hz,best_score,s0,before_floor;
    uint32_t blk,pick,look1,look2,strikes;
    unsigned initialized,init_band,frame,write,has_block,capture,armed,job,pos,late,ng,ng1,old,low1,low2,mask_note,mask_h,mask_next,before_slot;
    int best;
    int8_t vo[NB],got[6],got1[6];
    uint8_t rising[NB],last[5];
} px_engine;
_Static_assert(sizeof(px_engine)==7676,"manifest state size");

INLINE float rh_log2(float x) {
    union {float f; uint32_t i;} u={x};
    float ex=(float)((int)((u.i>>23)&255u)-127);
    u.i=(u.i&0x7fffffu)|0x3f800000u;
    float m=u.f;
    return ex+(-1.7417939f+(2.8212026f+(-1.4699568f+(0.44717955f-0.056570851f*m)*m)*m)*m);
}
INLINE float rh_sal(const float *q,unsigned m) {
    float a=q[m];
    if(m+12<NB) a+=.9f*q[m+12];
    if(m+19<NB) a+=.75f*q[m+19];
    if(m+24<NB) a+=.6f*q[m+24];
    if(m+28<NB) a+=.45f*q[m+28];
    if(m+31<NB) a+=.35f*q[m+31];
    return a;
}
INLINE unsigned harmonic(unsigned h) {
    return (0x3fcc4d80u>>(5u*h))&31u;
}
// Same suppression as upstream, updating sqrt(D) by the square root
// of the constant instead of re-running sqrt for five adjacent bins.
INLINE void mask_step(px_engine *e) {
    int m=(int)e->mask_note+(int)harmonic(e->mask_h);
    for(int dd=-2;dd<=2;dd++) {
        int i=m+dd;
        if(i<0||i>=NB) continue;
        float g=dd==0?.05f:(dd==1||dd==-1)?.04f:.3f;
        float qg=dd==0?.223606798f:(dd==1||dd==-1)?.2f:.547722558f;
        e->D[i]*=g; e->q[i]*=qg;
    }
    if(++e->mask_h==6) { e->job=e->mask_next; e->mask_h=0; }
}
INLINE void start_mask(px_engine *e,unsigned m,unsigned next) {
    e->mask_note=m; e->mask_h=0; e->mask_next=next; e->job=JOB_MASK;
}
INLINE void begin_scan(px_engine *e) {
    e->pos=4; e->best=-1; e->best_score=0.f; e->job=JOB_SCAN;
}
INLINE void count_note(px_engine *e,int m) {
    if(m<9) e->low1++;
    if(m<14) e->low2++;
}
INLINE void strike(px_engine *e,unsigned m) {
    if(e->vo[m]>=0) e->voice[(unsigned)e->vo[m]].on=0;
    int k=-1; float lo=1e9f;
    for(unsigned i=0;i<NV;i++) if(!e->voice[i].live) { k=(int)i; break; }
    if(k<0) for(unsigned i=0;i<NV;i++) {
        Voice *w=&e->voice[i];
        float l=(w->d1+w->d2)*w->rel*w->g*(w->on?1.f:.2f);
        if(l<lo) { lo=l; k=(int)i; }
    }
    Voice *u=&e->voice[k];
    if(e->vo[(unsigned)u->m]==k) e->vo[(unsigned)u->m]=-1;
    float f=e->freq[m];
    float db=3.0103f*rh_log2((e->energy[m]+1e-12f)/e->ref);
    float v=.45f+.55f*(db+24.f)*(1.f/24.f);
    if(v<.25f) v=.25f;
    if(v>1.f) v=1.f;
    u->inc=f*(1.f/48000.f); u->ph=0.f; u->pt=0.f;
    u->tinc=7.1f*f<9000.f?7.1f*f*(1.f/48000.f):0.f;
    u->tamp=u->tinc>0.f?e->bell*v:0.f;
    u->att=1.f; u->d1=.5f; u->d2=.5f;
    // exp(-x) at x <= 0.000074, float-equivalent to first order here.
    u->k2=1.f-e->invtd[m]*e->td0;
    u->i1=1.f; u->i2=1.f; u->rel=1.f;
    u->va=e->bark*v*(1.6f/6.2831853f);
    u->vb=e->bark*v*(.35f/6.2831853f);
    u->vc=e->bark*v*v*(.8f/6.2831853f);
    u->g=.3f+.7f*v; u->m=(int8_t)m; u->on=1; u->live=1;
    e->vo[m]=(int8_t)k; e->peak[m]=e->energy[m]; e->struck_at[m]=e->blk; e->strikes++;
}
INLINE void end_scan(px_engine *e) {
    if(e->best<0 || (e->ng && e->best_score<.25f*e->s0)) {
        e->job=JOB_STRIKE; e->pos=e->old; return;
    }
    if(!e->ng) e->s0=e->best_score;
    int m=e->best;
    e->got[e->ng++]=(int8_t)m; count_note(e,m);
    // Reset candidate scan before masking the selected note.
    begin_scan(e);
    start_mask(e,(unsigned)m,e->ng==6?JOB_STRIKE:JOB_SCAN);
    if(e->ng==6) e->pos=e->old;
}
INLINE void scan_step(px_engine *e) {
    unsigned m=e->pos++;
    if(e->D[m]>=.04f*e->dmax && e->D0[m]>=e->D0[m-1] && e->D0[m]>=e->D0[m+1] &&
        !(m<9 && e->low1) && !(m<14 && e->low2>=2) && (e->late || !e->ng || !e->rising[m])) {
        unsigned near=0;
        for(unsigned j=0;j<e->ng;j++) {
            int d=(int)e->got[j]-(int)m;
            if(d>=-1&&d<=1) near=1;
        }
        if(!near) {
            float s=rh_sal(e->q,m);
            if(s>e->best_score) { e->best_score=s; e->best=(int)m; }
        }
    }
    if(e->pos>=NB-12) end_scan(e);
}
// A bounded piece of rh_look per output sample. No 65-element stack
// arrays, no six-pass harmonic scan in an IRQ, no FFT.
INLINE void look_step(px_engine *e) {
    // Prevent compiler jump tables in the relocation-free LLFX image.
    volatile unsigned job=e->job;
    if(job==JOB_BEFORE) {
        unsigned m=e->pos++;
        float v=eb_expf(e->hist[e->before_slot][m]*.6931472f)-e->before_floor;
        e->before[m]=v>0.f?v:0.f;
        if(e->pos==NB) e->job=JOB_IDLE;
    } else if(job==JOB_PREP) {
        unsigned m=e->pos++;
        e->q[m]=eb_sqrtf(e->D[m]);
        if(e->pos==NB) {
            e->ng=e->old=e->low1=e->low2=0; e->s0=0.f;
            if(e->late&&e->ng1) { e->job=JOB_OLD; e->pos=0; }
            else begin_scan(e);
        }
    } else if(job==JOB_OLD) {
        // First pass: retain old notes and their unmasked score.
        if(e->pos<e->ng1) {
            int m=e->got1[e->pos++];
            float sc=rh_sal(e->q,(unsigned)m);
            if(sc>e->s0) e->s0=sc;
            e->got[e->ng++]=(int8_t)m; count_note(e,m);
            if(e->pos==e->ng1) { e->old=e->ng; }
        } else if(e->pos<2*e->ng1) {
            unsigned m=(unsigned)e->got[e->pos++-e->ng1];
            start_mask(e,m,JOB_OLD);
        } else {
            if(e->ng==6) {e->job=JOB_STRIKE;e->pos=e->old;}
            else begin_scan(e);
        }
    } else if(job==JOB_MASK) mask_step(e);
    else if(job==JOB_SCAN) scan_step(e);
    else if(job==JOB_STRIKE) {
        if(e->pos<e->ng) strike(e,(unsigned)e->got[e->pos++]);
        else if(e->late) e->job=JOB_IDLE;
        else {
            e->ng1=e->ng;
            for(unsigned j=0;j<e->ng;j++) e->got1[j]=e->got[j];
            e->job=JOB_RELEASE; e->pos=0;
        }
    } else if(job==JOB_RELEASE) {
        unsigned m=e->pos++;
        if(e->vo[m]>=0) {
            unsigned in=0;
            for(unsigned j=0;j<e->ng;j++) if(e->got[j]==(int)m) in=1;
            if(!in&&e->energy[m]<.063f*e->peak[m]) {
                e->voice[(unsigned)e->vo[m]].on=0; e->vo[m]=-1;
            }
        }
        if(e->pos==NB) e->job=JOB_IDLE;
    }
}
INLINE void block_band(px_engine *e,unsigned m) {
    float *acc=&e->acc[e->write^1u][m];
    float en=e->energy[m]+(*acc*(1.f/16.f)-e->energy[m])*.3f;
    *acc=0.f; e->energy[m]=en;
    float l=rh_log2(en+e->floor);
    if(e->blk>=3u) {
        float d=l-e->hist[(e->blk-3u)&7u][m];
        if(d>0.f)e->flux+=d;
    }
    if(e->capture) {
        float d=en-e->before[m];
        if(d<0.f)d=0.f;
        e->D[m]=e->D0[m]=d;
        if(d>e->dmax)e->dmax=d;
        e->rising[m]=(uint8_t)(e->blk>=4u&&l-e->hist[(e->blk-4u)&7u][m]>.66f);
    }
    e->hist[e->blk&7u][m]=l;
    if(en>e->emax)e->emax=en;
    if(e->vo[m]>=0) {
        if(en>e->peak[m])e->peak[m]=en;
        if(en<e->peak[m]*.001f&&e->blk-e->struck_at[m]>76u) {
            e->voice[(unsigned)e->vo[m]].on=0; e->vo[m]=-1;
        }
    }
}
INLINE void block_finish(px_engine *e) {
    float flux=e->flux*3.0103f;
    e->ref*=0.9997333689f;
    if(e->emax>e->ref)e->ref=e->emax;
    if(e->ref<1e-7f)e->ref=1e-7f;
    e->fx2=e->fx1; e->fx1=e->fx0; e->fx0=flux;
    if(e->fx1>3.f*e->flm+25.f && e->fx1>=e->fx2 && e->fx1>=e->fx0 &&
        e->blk-1u-e->pick>33u) {
        e->pick=e->blk-1u;
        e->before_slot=(e->blk-5u)&7u; e->before_floor=e->floor;
        e->job=JOB_BEFORE; e->pos=0;
        if(e->blk<5u) {
            for(unsigned m=0;m<NB;m++)e->before[m]=0.f;
            e->job=JOB_IDLE;
        }
        // 50 and 93 ms after the pick, preserving the donor's times.
        e->look1=e->pick+38u; e->look2=e->pick+70u; e->armed=1u; e->ng1=0;
    } else if(e->capture) {
        if(e->dmax>=e->ref*.002f&&e->dmax>=1e-5f) {
            e->late=e->capture==2u; e->pos=0; e->job=JOB_PREP;
        }
        if(e->capture==1u)e->armed=2u;
        else e->armed=0u;
    }
    e->flm+=(flux-e->flm)*.01f; e->blk++;
}
INLINE void init_step(px_engine *e) {
    unsigned m=e->init_band++;
    float f=e->init_hz; e->freq[m]=f;
    float w=TWOPI_F*f*(1.f/12000.f);
    float al=eb_sinf(w)*(1.f/24.f), inv=1.f/(1.f+al);
    e->c0[m]=al*inv; e->c1[m]=-2.f*eb_cosf(w)*inv; e->c2[m]=(1.f-al)*inv;
    float td=4.f*eb_sqrtf(110.f/f);
    if(td<.8f)td=.8f;
    if(td>7.f)td=7.f;
    e->invtd[m]=1.f/td;
    e->vo[m]=-1;
    e->init_hz*=1.0594630943593f;
}
INLINE void analysis(px_engine *e,float xd) {
    if(e->init_band<NB) { init_step(e); return; }
    // Interleave the 65 cascades over four frames. All see the same
    // decimated sample; each band retains its own original 12 kHz rate.
    unsigned phase=e->frame&3u;
    if(!phase)e->held=xd;
    for(unsigned m=phase;m<NB;m+=4) {
        float c=e->c0[m],a=e->c1[m],b=e->c2[m];
        float *s=e->z[m];
        float u=c*e->held,y=u+s[0];
        s[0]=s[1]-a*y;s[1]=-u-b*y;
        u=c*y;y=u+s[2];s[2]=s[3]-a*y;s[3]=-u-b*y;
        e->acc[e->write][m]+=y*y;
    }
    if(e->has_block) {
        if(!e->frame) {
            e->floor=e->ref*1e-4f; e->emax=e->flux=e->dmax=0.f;
            e->capture=e->armed==1u&&e->blk==e->look1?1u:
                        e->armed==2u&&e->blk==e->look2?2u:0u;
        }
        block_band(e,e->frame);
        if(e->frame==63u) {
            block_band(e,64); block_finish(e);
        }
    }
    if(++e->frame==64u) {
        e->frame=0; e->write^=1u; e->has_block=1u;
    }
}
INLINE float synth(px_engine *e) {
    float s=0.f;
    for(unsigned i=0;i<NV;i++) {
        Voice *u=&e->voice[i];
        if(!u->live)continue;
        float w=wrap1(u->ph+(u->va*u->i1+u->vb+u->vc*u->i2)*sin_hq(u->ph));
        float y=sin_hq(w);
        if(u->tamp>1e-4f) {
            y+=lfo_sin(u->pt)*u->tamp; u->pt=wrap1(u->pt+u->tinc);u->tamp*=0.9995834201f;
        }
        s+=y*(1.f-u->att)*(u->d1+u->d2)*u->rel*u->g;
        u->ph=wrap1(u->ph+u->inc);
        u->att*=0.9827887246f;u->d1*=0.9998842660f;u->d2*=u->k2;
        u->i1*=0.9999166701f;u->i2*=0.9994049390f;
        if(!u->on)u->rel*=0.9997685453f;
        if((!u->on&&u->rel<1e-4f)||u->d1+u->d2<1e-5f) {
            if(e->vo[(unsigned)u->m]==(int)i)e->vo[(unsigned)u->m]=-1;
            u->live=0;
        }
    }
    s*=.25f;
    float z=px_tanh(e->nl*s+.3f*s*s)*e->invnl;
    e->lp+=(z-e->lp)*0.5440618722f;
    e->trem=wrap1(e->trem+4.6f/48000.f);
    return e->lp*(1.f-e->tdep+e->tdep*lfo_sin(e->trem))*.5f;
}
void llfx_process(void *state,const uint8_t *p,int32_t *pcm,unsigned frames) {
    px_engine *e=state;
    unsigned changed=!e->initialized;
    for(unsigned j=0;j<CONTROL_COUNT;j++)changed|=e->last[j]!=p[j];
    if(changed) {
        e->td0=px_exp2(1.5f-3.f*f01(p[0]))*(1.f/48000.f);
        e->bark=.25f+1.5f*f01(p[1]); e->nl=1.f+.6f*f01(p[1]);e->invnl=1.f/e->nl;
        e->bell=.56f*f01(p[2]);e->tdep=.44f*f01(p[3]);e->dry=f01(p[4]);
        for(unsigned j=0;j<CONTROL_COUNT;j++)e->last[j]=p[j];
        if(!e->initialized) {
            bq_lowpass(&e->aa,48000.f,4000.f,.7f);
            e->ref=1e-7f;e->pick=0u-1000u;e->init_hz=65.4063913f;
            e->dry_current=e->dry;e->initialized=1;
        }
    }
    for(unsigned i=0;i<frames;i++,pcm+=2) {
        float x=(float)llfx_mono(pcm)*(1.f/8388608.f);
        float xd=bq_run(&e->aa,x);
        analysis(e,xd); look_step(e);
        // Keep the dry input stereo and at its requested gain.
        // Match the donor's -8.8 dB wet calibration.
        float y=synth(e)*.3630780548f;
        e->dry_current+=(e->dry-e->dry_current)*.008f;
        float wet=y*8388608.f;
        pcm[0]=llfx_audio_sample(pcm[0]*e->dry_current+wet);
        pcm[1]=llfx_audio_sample(pcm[1]*e->dry_current+wet);
    }
}
