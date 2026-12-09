// SPDX-License-Identifier: GPL-3.0-only
// TNMSCHN EP: experimental note-free electric-piano resynthesis.
// Same 24-band spacing as TNMSCHN; continuous complex carriers instead
// of pitch decisions, note allocation, or triggered fixed-note oscillators.
#include "llfx.h"
#include "levels.h"
#define INLINE static inline __attribute__((always_inline))
enum { NB=24 };
typedef struct {
    float re,im,ca,sa,feed;
    float half,half0,rc,rs,pr,pi;
    float env,inv,slow,ring,follow,hit;
    float loss_scale,bell_weight,velocity;
} Tine;
typedef struct {
    Tine band[NB];
    LlfxLevels levels;
    float group[4],in1,in2,held,pair;
    float tone_z,dc_x,dc_y,trem;
    float decay,bark,bell,ring,tone,tremolo;
    float init_w;
    unsigned init_band,frame,decay_code,ready;
} State;
_Static_assert(sizeof(State)==2044,"manifest state size");

INLINE float absf(float x) { return x<0.f?-x:x; }
INLINE float clamp(float x,float lo,float hi) { return x<lo?lo:x>hi?hi:x; }
INLINE float positive(float x) { return x>0.f?x:0.f; }
INLINE float sin_turn(float p) {
    return p<.5f?16.f*p*(.5f-p):-16.f*(p-.5f)*(1.f-p);
}
INLINE void rotation(Tine *b) {
    float h=b->half,h2=h*h,inv=1.f/(1.f+h2);
    b->rc=(1.f-h2)*inv; b->rs=2.f*h*inv;
}
INLINE void init_band(State *s) {
    unsigned j=s->init_band++;
    Tine *b=&s->band[j];
    float w=s->init_w,w2=w*w;
    float sn=w*(1.f+w2*(-1.f/6.f+w2*(1.f/120.f-w2/5040.f)));
    float cs=1.f+w2*(-.5f+w2*(1.f/24.f-w2/720.f));
    // Complex one-pole, Q ~ 8; 12 kHz in each lane. Two-semitone centers.
    float rho=1.f-w*(1.f/16.f);
    b->ca=rho*cs; b->sa=rho*sn; b->feed=2.f*(1.f-rho);
    b->half0=b->half=sn/(1.f+cs); b->rc=cs; b->rs=sn;
    b->loss_scale=.60f+.060f*j;
    // The fifth harmonic must remain below the 6 kHz Nyquist limit.
    // Fade it out over the highest few bands rather than alias the bell.
    b->bell_weight=clamp((1.0f-w)*3.f,0.f,1.f);
    b->bell_weight*=clamp((.59f-w)*8.f,0.f,1.f);
    s->init_w=w*1.12246204830937f;
}
INLINE void control(State *s,Tine *b,unsigned j,float oldr,float oldi) {
    float a=absf(b->re),c=absf(b->im);
    float hi=a>c?a:c,lo=a>c?c:a;
    float mag=hi+.375f*lo;
    b->env+=(mag-b->env)*(mag>b->env?.40f:.14f);
    b->inv=mag>1.e-5f?1.f/(mag+1.e-6f):0.f;
    float rise=clamp((b->env-b->slow)*b->inv,0.f,1.f);
    b->slow+=(b->env-b->slow)*.025f;
    b->hit*=.984f;
    if(rise>b->hit)b->hit=rise;
    b->velocity=clamp(b->env*5.f,0.f,1.f);
    // Keep the resonant after-ring mainly in the locally prominent bands.
    // This is a soft weight, not a winner or note detector.
    float left=j?s->band[j-1].env:0.f,right=j+1<NB?s->band[j+1].env:0.f;
    float adj=left>right?left:right;
    float prominence=1.f;
    if(adj>b->env&&adj>.00015f)
        prominence=.10f+.90f*clamp((b->env/adj-.30f)*(1.f/.70f),0.f,1.f);
    float target=b->env*prominence;
    b->ring*=1.f-s->decay*b->loss_scale;
    if(target>b->ring&&target>.00015f)b->ring=target;
    if(b->ring<1.e-5f)b->ring=0.f;
    // Follow live band phase until its energy falls; then allow the
    // continuous phase increment to ring. No note number is calculated.
    float threshold=b->ring*s->ring;
    float follow=0.f;
    if(b->env>.00012f&&b->inv>0.f) {
        if(b->env>=threshold*.75f||threshold<.00015f)follow=.85f;
        else follow=.85f*clamp((b->env/threshold-.20f)*(1.f/.55f),0.f,1.f);
    }
    b->follow=follow;
    if(follow>.45f) {
        float dot=oldr*b->re+oldi*b->im;
        float cross=oldr*b->im-oldi*b->re;
        if(dot>1.e-10f) {
            // A local phase derivative, not a pitch classifier. Bound
            // excursions to the band's neighborhood on ambiguous input.
            float t=clamp(cross/dot,0.f,.85f),t2=t*t;
            float root=1.f+t2*(.5f+t2*(-.125f+t2*(.0625f-.0390625f*t2)));
            float half=clamp(t/(1.f+root),b->half0*.78f,b->half0*1.27f);
            b->half+=.16f*(half-b->half);
            rotation(b);
        }
    } else if(b->ring>0.f) {
        // Correct small amplitude drift of the free complex carrier.
        float norm=b->pr*b->pr+b->pi*b->pi;
        if(norm>.35f&&norm<1.6f) {
            float g=1.5f-.5f*norm;
            b->pr*=g; b->pi*=g;
        }
    }
}
INLINE float lane(State *s,unsigned group,unsigned tick) {
    float sum=0.f,x=s->held;
    for(unsigned j=group;j<NB;j+=4) {
        Tine *b=&s->band[j];
        float oldr=b->re,oldi=b->im;
        b->re=b->ca*oldr-b->sa*oldi+b->feed*x;
        b->im=b->sa*oldr+b->ca*oldi;
        // Six groups of control ticks are spread across the four lanes.
        if(((tick+(j>>2))&7u)==0)control(s,b,j,oldr,oldi);
        if(b->env<1.e-5f&&b->ring==0.f) { b->pr=0.f;b->pi=0.f;continue; }
        float nr=clamp(b->re*b->inv,-1.08f,1.08f),ni=clamp(b->im*b->inv,-1.08f,1.08f);
        float r=b->rc*b->pr-b->rs*b->pi,im=b->rs*b->pr+b->rc*b->pi;
        b->pr=r+b->follow*(nr-r); b->pi=im+b->follow*(ni-im);
        // RING=0 is an entirely input-driven waveshaper. The ring branch
        // uses the same phase-continuous carrier, with independent decay.
        float tail=s->ring*positive(b->ring-b->env);
        float amp=b->env+tail;
        float blend=tail>0.f?1.f-b->follow*(1.f/.85f):0.f;
        float u=nr+blend*(b->pr-nr),v=ni+blend*(b->pi-ni);
        float uu=u*u,vv=v*v,h2=uu-vv,h3=u*(uu-3.f*vv);
        float drive=s->bark*(.20f+.60f*b->velocity+.20f*b->hit);
        float o=u+(.03f+.14f*drive)*h2+(.04f+.40f*drive)*h3;
        float bell=s->bell*b->hit*b->bell_weight;
        if(bell>.0001f) {
            // Short high partial in the tine strike, followed by mellow
            // body. Complex fifth harmonic uses no oscillator or trig.
            float h3i=v*(3.f*uu-vv);
            float h5=h3*h2-h3i*(2.f*u*v);
            o+=.38f*bell*h5;
        }
        sum+=amp*o;
    }
    return sum;
}
void llfx_process(void *state,const uint8_t *p,int32_t *pcm,unsigned frames) {
    State *s=state;
    unsigned d=p[0]+((unsigned)p[1]<<8);
    if(d<100u)d=100u;
    if(d>2000u)d=2000u;
    const float bark=.01f*p[2],bell=.01f*p[3],ring=.01f*p[4],tone=.12f+.48f*.01f*p[5],trem=.44f*.01f*p[6];
    if(!s->ready||d!=s->decay_code) {
        s->decay_code=d;s->decay=1.f/(1.5f*d); // one tick per 8 analysis samples
    }
    llfx_levels_set(&s->levels,p[7],p[8]);
    if(!s->ready) {
        s->bark=bark;s->bell=bell;s->ring=ring;s->tone=tone;s->tremolo=trem;
        s->init_w=.0418879020479f;s->ready=1;
    }
    for(unsigned i=0;i<frames;i++,pcm+=2) {
        float x=(float)llfx_mono(pcm)*(1.f/8388608.f);
        // Two low-pass poles plus a four-sample boxcar before decimation.
        s->in1+=.40f*(x-s->in1);s->in2+=.40f*(s->in1-s->in2);
        s->pair+=s->in2;
        unsigned g=s->frame&3u;
        if(!g) {
            s->bark+=.008f*(bark-s->bark);s->bell+=.008f*(bell-s->bell);
            s->ring+=.008f*(ring-s->ring);s->tone+=.008f*(tone-s->tone);
            s->tremolo+=.008f*(trem-s->tremolo);
        }
        // One-time coefficient work is bounded to one band per frame.
        // Six bands per frame thereafter: 24 filters at 12 kHz, not one
        // 24-band burst on each fourth frame.
        if(s->init_band<NB)init_band(s);
        else s->group[g]=lane(s,g,s->frame>>2);
        if(g==3u) { s->held=s->pair*.25f;s->pair=0.f; }
        s->frame++;
        float y=.42f*(s->group[0]+s->group[1]+s->group[2]+s->group[3]);
        float dc=y-s->dc_x+.9975f*s->dc_y;
        s->dc_x=y;s->dc_y=dc;s->tone_z+=s->tone*(dc-s->tone_z);
        s->trem+=4.6f/48000.f;if(s->trem>=1.f)s->trem-=1.f;
        y=s->tone_z*(1.f-s->tremolo+s->tremolo*sin_turn(s->trem));
        llfx_levels_tick(&s->levels);
        float w=y*(8388608.f*s->levels.wet);
        pcm[0]=llfx_audio_sample(pcm[0]*s->levels.dry+w);
        pcm[1]=llfx_audio_sample(pcm[1]*s->levels.dry+w);
    }
}
