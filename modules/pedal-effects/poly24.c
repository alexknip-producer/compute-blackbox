// SPDX-License-Identifier: GPL-3.0-only
// Derived from TNMSCHN ALPHA (Pocket Synth POLY mode, isod89 contributors,
// upstream e5934968ec6c397958a5b099883f250e8934672f).
// POLY24: 24 kHz streaming spectral waveshaper, optional tracked oscillator
// release, staggered all-pass drift, 48 kHz resonant VCF. No audio buffers.
#include "dsp.h"
#include "levels.h"
enum { NB=24 };
#define P_DRIVE llfx_bits(v,0,7)
#define P_SUB llfx_bits(v,7,7)
#define P_OCT_UP llfx_bits(v,14,7)
#define P_Q llfx_bits(v,21,6)
#define P_FLATTEN llfx_bits(v,27,7)
#define P_ATTACK llfx_bits(v,34,11)
#define P_RELEASE llfx_bits(v,45,14)
#define P_DRIFT llfx_bits(v,59,7)
#define P_DRIFT_RATE llfx_bits(v,66,7)
#define P_DRIFT_PHASE llfx_bits(v,73,11)
#define P_DRIFT_WAVE llfx_bits(v,84,2)
#define P_FILTER llfx_bits(v,86,3)
#define P_POSITION llfx_bits(v,89,1)
#define P_CUTOFF llfx_bits(v,90,7)
#define P_RESONANCE llfx_bits(v,97,7)
#define P_ENV_AMOUNT llfx_bits(v,104,8)
#define P_ENV_SENS llfx_bits(v,112,6)
#define P_ENV_ATTACK llfx_bits(v,118,9)
#define P_ENV_DECAY llfx_bits(v,127,11)
#define P_LFO_SYNC llfx_bits(v,138,5)
#define P_LFO_RATE llfx_bits(v,143,7)
#define P_LFO_DEPTH llfx_bits(v,150,7)
#define P_LFO_WAVE llfx_bits(v,157,3)
#define P_DRY llfx_bits(v,160,7)
#define P_WET llfx_bits(v,167,7)
typedef struct {
    float z1,z2,env,inv,prev,ff,lift,ref,period,lastfrac,osc,inc;
    float tailamp,mix,minenv,gate,apz,apa,driftprev,rand0,rand1,lastout,artgain;
    unsigned age,valid,tail,artage,seed;
} Band;
typedef struct { float b0,a1,a2,w,nominal; } Coeff;
typedef struct { float s1,s2; } SVF;
typedef struct {
    Band b[NB]; Coeff c[NB]; LlfxLevels levels;
    SVF f1,f2;
    float input_pair,wet_now,dc_x,dc_y,band_peak;
    float drive,sub,up,flatten,attack_inv,relcoef,drift,drate,dspread,dphase;
    float cutoff,res,envamt,envsens,eattack,edecay,env,envpeak,lrate,ldepth,lphase,lheld;
    float g,k,ga,gb,gc,ha,hb,hc,cut_smooth,wetfade,res_sat;
    unsigned phase,tick,init,q,qindex,qpass,attack,release,dwave,filter,position;
    unsigned lwave,lfo_tick,seed,filter_req,position_req,transition;
    uint32_t keys[8];
} State;
_Static_assert(sizeof(State)<=4096,"POLY24 state capacity");
INLINE float clip(float x,float lo,float hi) {return x<lo?lo:x>hi?hi:x;}
INLINE float ab(float x) {return x<0.f?-x:x;}
INLINE float wrap(float x) {return x-(int)x;}
INLINE float sine(float p) {float y=lfo_sin(p);return y+.225f*(y*ab(y)-y);}
INLINE float rnd(unsigned *s) {
    unsigned x=*s;if(!x)x=0x9e3779b9u;
    x^=x<<13;x^=x>>17;x^=x<<5;*s=x;
    return (float)(x&65535u)*(2.f/65535.f)-1.f;
}
INLINE float cubic(float x) {x=clip(x,-1.5f,1.5f);return x-.148148148f*x*x*x;}
INLINE float wave(float p,unsigned w,float held) {
    if(w==1)return 1.f-4.f*ab(p-.5f);
    if(w==2)return p<.5f?1.f:-1.f;
    if(w==3)return 2.f*p-1.f;
    if(w==4)return 1.f-2.f*p;
    if(w==5)return held;
    return sine(p);
}
INLINE void coeff(Coeff *c,float q) {
    float w=c->w,w2=w*w;
    float sn=w*(1.f+w2*(-1.f/6.f+w2*(1.f/120.f-w2/5040.f)));
    float cs=1.f+w2*(-.5f+w2*(1.f/24.f-w2/720.f));
    float a=sn*q, inv=1.f/(1.f+a);
    c->b0=a*inv;c->a1=-2.f*cs*inv;c->a2=(1.f-a)*inv;
}
INLINE void art(State *s,Band *b) {
    if(b->artage&&(b->env<.00008f||b->env<.005f*s->band_peak)) {
        b->artage=0;b->artgain=0.f;
    }
    if(!b->artage) {
        if(b->env<.00015f||b->env<.01f*s->band_peak)return;
        b->artage=1;
    }
    b->artgain=clip((b->artage-1)*s->attack_inv,0.f,1.f);
    if(b->artage<6001u)++b->artage;
}
// Positive zero crossings are measured before drift and shaping.
// Accept only repeatable periods near the band center. Fractional crossing
// interpolation avoids integer-sample tuning error.
INLINE void track(Band *b,const Coeff *c,float y,float peak) {
    if(b->age<1024u)++b->age;
    if(y>=0.f&&b->prev<0.f) {
        if(b->env>.0002f&&b->env>.012f*peak) {
            float frac=y/(y-b->prev);
            float per=(float)b->age+b->lastfrac-frac;
            if(b->age>0&&per>.70f*c->nominal&&per<1.43f*c->nominal) {
                if(b->period>0.f&&ab(per-b->period)<.07f*b->period) {
                    b->period+=.25f*(per-b->period);
                    if(b->valid<8u)++b->valid;
                    if(b->valid>=3u)b->inc=1.f/b->period;
                } else {b->period=per;b->valid=1;}
            } else b->valid=0;
            b->lastfrac=frac;
        }
        b->age=0;
    }
}
INLINE float drift_sample(State *s,Band *b,const Coeff *c,float x,unsigned j,unsigned update) {
    if(s->drift==0.f)return x;
    if(update) {
        float p=wrap(s->dphase+j*s->dspread);
        float m;
        if(s->dwave==2) {
            if(p<b->driftprev){b->rand0=b->rand1;b->rand1=rnd(&b->seed);}
            m=b->rand0+(b->rand1-b->rand0)*p*p*(3.f-2.f*p);
        } else m=wave(p,s->dwave,0.f);
        b->driftprev=p;
        // Frequency-dependent first-order all-pass lattice. Modulate
        // pole distance, not BPF centers. Bounded even at maximum depth.
        float t=.5f*c->w*(1.f+.90f*s->drift*m);
        float a=clip(1.f-2.f*t*(1.f-t+t*t),.25f,.9997f);
        b->apa+=.35f*(a-b->apa);
    }
    float old=b->apz, d=b->apa*(old-x);
    b->apz=x+d;return old+d;
}
INLINE float half(State *s,float x) {
    if(s->qpass&&!(s->tick&7u)) {
        unsigned j=s->qindex;coeff(&s->c[j],1.f/s->q);
        if(++s->qindex==NB){s->qindex=0;s->qpass=0;}
    }
    if(s->drift>0.f)s->dphase=wrap(s->dphase+s->drate*(1.f/24000.f));
    float peak=0.f,sum=0.f;
    for(unsigned j=0;j<NB;++j) {
        Band *b=&s->b[j];Coeff *c=&s->c[j];
        float v=c->b0*x,y=v+b->z1;
        b->z1=b->z2-c->a1*y;b->z2=-v-c->a2*y;
        float a=ab(y);
        b->env+=(a-b->env)*(a>b->env?.0369f:.003684f);
        if(b->env>peak)peak=b->env;
        unsigned update=((s->tick+j)&7u)==0;
        if(update) {
            b->inv=b->env>1.e-5f?1.f/(1.6f*b->env):0.f;
            if(s->flatten>0.f&&b->env>.0001f&&b->inv>0.f) {
                float ratio=1.6f*b->inv*s->band_peak;
                float t=clip(ratio-1.f,0.f,3.f);
                if(ratio>4.f)t*=clip((12.f-ratio)*.125f,0.f,1.f);
                t*=clip((b->env-.0001f)*3333.3333f,0.f,1.f);
                b->lift+=.12f*(t-b->lift);
            } else b->lift+=.12f*(0.f-b->lift);
            if(s->attack)art(s,b);
        }
        float u=b->inv>0.f?y*b->inv:0.f, amplitude=b->env;
        if(s->release) {
            if(!b->tail)track(b,c,y,s->band_peak);
            if(update) {
                if(!b->tail) {
                    b->ref+=(b->env-b->ref)*(b->env>b->ref?.12f:.002f);
                    if(b->valid>=3u&&b->inc>0.f&&b->ref>.0004f&&
                       b->env<.60f*b->ref&&b->ref>.015f*s->band_peak&&
                       b->age<2.f*c->nominal) {
                        b->tail=1;b->tailamp=b->env;
                        b->gate=b->ref;b->minenv=b->env;
                        b->osc=wrap(((float)b->age+b->lastfrac)*b->inc);
                    }
                } else {
                    if(b->env<b->minenv)b->minenv=b->env;
                    if(b->env>.0002f&&b->env>.28f*b->gate&&
                       b->env>1.8f*b->minenv) {
                        b->tail=0;b->ref=b->env;b->valid=0;
                    }
                }
            }
            if(b->tail||b->mix>0.f) {
                float target=b->tail?1.f:0.f;
                b->mix+=.0125f*(target-b->mix);
                if(!b->tail&&b->mix<.0001f)b->mix=0.f;
                b->osc=wrap(b->osc+b->inc);
                u+=b->mix*(sine(b->osc)-u);
                amplitude+=b->mix*(b->tailamp-amplitude);
                b->tailamp*=s->relcoef;
                if(b->tailamp<.000001f) {
                    b->tailamp=0.f;
                    if(b->tail){b->tail=0;b->valid=0;b->ref=b->env;}
                }
            }
        } else if(b->tail||b->mix>0.f) {
            b->tail=b->valid=0;b->mix=b->tailamp=b->ref=0.f;
        }
        b->prev=y;
        if(amplitude<1.e-5f)continue;
        u=drift_sample(s,b,c,u,j,update);
        if(u>=0.f&&b->lastout<0.f)b->ff=b->ff>0.f?-1.f:1.f;
        b->lastout=u;
        float o=cubic(s->drive*u);
        if(s->sub>0.f)o+=s->sub*b->ff;
        if(s->up>0.f)o+=s->up*(2.f*ab(u)-.9f);
        if(s->flatten>0.f)amplitude*=1.f+s->flatten*b->lift;
        if(s->attack&&!b->tail)amplitude*=b->artgain;
        sum+=o*amplitude;
    }
    s->band_peak=peak;++s->tick;
    return 8.f*sum;
}
INLINE float ratep(unsigned v,float lo,float slope){return lo*exp2_control(v*slope);}
INLINE float envpole(float ms){return 1.f-exp2_control(-.96179669f/ms);}
INLINE void filter_coeff(State *s) {
    float x=clip(s->cut_smooth,30.f,12000.f)*(.00006544984695f),x2=x*x;
    float g=x*(1.f+x2*(.3333333333f+x2*(.1333333333f+x2*(.053968254f+x2*.0218694885f))));
    s->g=g;s->k=1.41421356f-1.33421356f*s->res;
    s->ga=1.f/(1.f+g*(g+s->k));s->gb=g*s->ga;s->gc=g*s->gb;
    s->ha=1.f/(1.f+g*(g+1.41421356f));s->hb=g*s->ha;s->hc=g*s->hb;
}
INLINE float sv(SVF *f,float x,float a,float b,float c,float k,float g,float sat,unsigned type) {
    // TPT SVF; bounded feedback and input for high graph headroom.
    x=clip(x,-8.f,8.f);
    float v=x-f->s2, bp=a*f->s1+b*v,lp=f->s2+b*f->s1+c*v;
    // At high resonance introduce a cubic dissipative term in the
    // resonant loop, not an output clipper. Estimate the additional
    // positive damping from the linear predictor, then solve the TPT
    // step with that damping. This keeps both integrators consistent.
    // The knee is bounded; low levels retain the linear resonance.
    if(sat>0.f) {
        float damping=sat*clip(2.f*bp*bp,0.f,1.f);
        bp=bp/(1.f+b*damping);
        lp=f->s2+g*bp;
        k+=damping;
    }
    f->s1=clip(2.f*bp-f->s1,-16.f,16.f);f->s2=clip(2.f*lp-f->s2,-16.f,16.f);
    if(type==3)return bp;
    if(type==4)return x-k*bp-lp;
    return lp;
}
INLINE float vcf(State *s,float x) {
    float y=sv(&s->f1,x,s->ga,s->gb,s->gc,s->k,s->g,s->res_sat,s->filter);
    if(s->filter==2)y=sv(&s->f2,y,s->ha,s->hb,s->hc,1.41421356f,s->g,0.f,1);
    return y;
}
INLINE void control_tick(State *s,float hz) {
    // Detector-only sensitivity; the audio path remains at its original gain.
    float target_env=clip(s->envpeak*s->envsens,0.f,1.f);
    s->env+=(target_env-s->env)*(target_env>s->env?s->eattack:s->edecay);
    s->envpeak=0.f;
    if(s->ldepth>0.f) {
        s->lphase+=hz*(32.f/48000.f);
        if(s->lphase>=1.f){s->lphase=wrap(s->lphase);if(s->lwave==5)s->lheld=rnd(&s->seed);}
    }
    float oct=s->envamt*s->env+s->ldepth*wave(s->lphase,s->lwave,s->lheld);
    float target=clip(s->cutoff*exp2_control(clip(oct,-8.f,8.f)),30.f,12000.f);
    s->cut_smooth+=.25f*(target-s->cut_smooth);
    filter_coeff(s);s->lfo_tick=32;
}
INLINE void configure(State *s,const uint8_t *v) {
    unsigned changed=!s->init;
    for(unsigned i=0;i<8;++i){uint32_t k=llfx_clock_word(v,i*4);if(s->keys[i]!=k)changed=1;s->keys[i]=k;}
    if(!changed)return;
    unsigned first=!s->init;
    s->drive=.25f*exp2_control(P_DRIVE*(1.f/15.f));
    s->sub=.01f*clip(P_SUB,0.f,100.f);s->up=.01f*clip(P_OCT_UP,0.f,100.f);
    s->flatten=.01f*clip(P_FLATTEN,0.f,100.f);
    unsigned q=(unsigned)clip(P_Q,4.f,40.f);
    if(first||q!=s->q){s->q=q;s->qpass=1;s->qindex=0;}
    s->attack=3u*P_ATTACK;
    s->attack_inv=1.f/(s->attack?s->attack:1u);
    s->release=P_RELEASE;
    s->relcoef=s->release?exp2_control(-9.965784285f/(24.f*s->release)):0.f;
    s->drift=.01f*clip(P_DRIFT,0.f,100.f);s->drate=ratep(P_DRIFT_RATE,.05f,.079068906f);
    s->dspread=P_DRIFT_PHASE*(1.f/(360.f*23.f));s->dwave=P_DRIFT_WAVE;
    s->filter_req=P_FILTER;s->position_req=P_POSITION;
    s->cutoff=ratep(P_CUTOFF,30.f,.086438562f);
    s->res=.01f*clip(P_RESONANCE,0.f,100.f);
    // Continuous onset at RESONANCE 65; no extra per-sample work below it.
    float sat=clip((s->res-.65f)*(1.f/.35f),0.f,1.f);
    s->res_sat=.85f*sat*sat*(3.f-2.f*sat);
    s->envamt=((int)clip(P_ENV_AMOUNT,0.f,200.f)-100)*.06f;
    s->envsens=exp2_control(clip(P_ENV_SENS,0.f,36.f)*.166096405f);
    s->eattack=envpole(clip(P_ENV_ATTACK,1.f,500.f));s->edecay=envpole(clip(P_ENV_DECAY,5.f,2000.f));
    s->lrate=ratep(P_LFO_RATE,.02f,.099657843f);
    s->ldepth=.04f*clip(P_LFO_DEPTH,0.f,100.f);s->lwave=P_LFO_WAVE;
    llfx_levels_set(&s->levels,P_DRY,P_WET);
    if(first) {
        float w=.0209439510239f,nom=300.f;
        for(unsigned j=0;j<NB;++j) {
            Coeff *c=&s->c[j];Band *b=&s->b[j];c->w=w;c->nominal=nom;coeff(c,1.f/q);
            b->apa=clip(1.f-w,.25f,.9997f);b->seed=0x97e2c34du+12347u*j;
            b->rand0=rnd(&b->seed);b->rand1=rnd(&b->seed);
            w*=1.12246204830937f;nom*=.89089871814f;
        }
        s->seed=0x4af23b61u;s->lheld=rnd(&s->seed);
        s->filter=s->filter_req;s->position=s->position_req;s->wetfade=1.f;
        s->cut_smooth=s->cutoff;filter_coeff(s);s->qpass=0;s->init=1;
    }
}
void llfx_process(void *state,const uint8_t *p,int32_t *pcm,unsigned frames) {
    State *s=state;
    if(p[LLFX_RESET]) {
        volatile uint32_t *z=(volatile uint32_t *)s;
        for(unsigned i=0;i<sizeof(*s)/4;++i)z[i]=0;
    }
    const uint8_t *v=llfx_parameter_data(p);configure(s,v);
    float hz=clip(llfx_sync_hz(p,s->lrate),.001f,60.f);
    for(unsigned i=0;i<frames;++i,pcm+=2) {
        float input=(float)llfx_mono(pcm)*(1.f/LLFX_FS);
        if(s->filter!=s->filter_req||s->position!=s->position_req) {
            s->wetfade-=1.f/128.f;
            if(s->wetfade<=0.f) {
                s->wetfade=0.f;s->filter=s->filter_req;s->position=s->position_req;
                s->f1.s1=s->f1.s2=s->f2.s1=s->f2.s2=0.f;s->lfo_tick=0;
            }
        } else if(s->wetfade<1.f)s->wetfade=clip(s->wetfade+1.f/128.f,0.f,1.f);
        if(s->filter) {
            float a=ab(input);if(a>s->envpeak)s->envpeak=a;
            if(!s->lfo_tick)control_tick(s,hz);
            --s->lfo_tick;
            if(!s->position)input=vcf(s,input);
        }
        float wet=s->wet_now;
        if(s->phase) {
            float old=s->wet_now;s->wet_now=half(s,.5f*(s->input_pair+input));
            wet=.5f*(old+s->wet_now);
        } else s->input_pair=input;
        s->phase^=1u;
        float dc=wet-s->dc_x+.998f*s->dc_y;
        s->dc_x=wet;s->dc_y=dc;
        if(s->filter&&s->position)dc=vcf(s,dc);
        llfx_levels_tick(&s->levels);
        float out=dc*(LLFX_FS*s->levels.wet*s->wetfade);
        pcm[0]=llfx_audio_sample(pcm[0]*s->levels.dry+out);
        pcm[1]=llfx_audio_sample(pcm[1]*s->levels.dry+out);
    }
}
