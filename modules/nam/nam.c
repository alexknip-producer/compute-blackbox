// SPDX-License-Identifier: GPL-3.0-only
#include "llfx.h"
#include "volume.h"

// The editor places a 32-byte geometry header and the packed models immediately
// before this position-independent entry. The local call saves its PC (origin+6).
__asm__(".text\n.balign 4\n.local nam_origin\nnam_origin:\n"
        "r2 = rets\ncall .Lnam_pc\n.Lnam_pc:\nr0 = rets\nr0 += -6\nrets = r2\nrts\n");
extern const uint8_t *nam_origin(void);
#include "kernels.inc"

enum { BLOCK=16, LAYERS=23, MODEL_WORDS=1872 };
typedef struct {
    const int32_t *weights, *const *taps;
    int k;
    const int32_t *input;
    int32_t *result;
    int rows, groups;
    const int32_t *end;
    int wrap_bytes;
} Dot;
typedef struct {
    const int32_t *z, *x;
    int stride;
    const int32_t *unused;
    int32_t *sum, *out;
    int n;
    const int32_t *residual;
} Post;
extern void pxn_rdm6_asm(Dot *), pxn_rdm15_asm(Dot *), pxn_rdl16_asm(Dot *);
extern void pxn_post5_asm(const Post *);

// Layer hand-off adapted from EttoreBox v40.5 pxn_lp_a/pxn_lp_b.
// The boundary layer writes q instead of touching the next core's ring.
enum { QUANTUM=8 };
typedef struct {
    int32_t input[QUANTUM], z[3*QUANTUM], sum[3*QUANTUM], q[3*QUANTUM];
    unsigned age;
    int32_t *storage;
    const int32_t *weights;
} Job;
typedef struct {
    int32_t history[22176];
    Job job[2];
    uint16_t pos[LAYERS+1], age;
    uint8_t selected;
    LlfxVolume in_gain, out_gain;
} Nam;

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Nam *s = state;
    const uint8_t *geometry = nam_origin()-32;
    const unsigned model=p[0], bank=p[3], split=p[4], suffix=p[5];
    if (model>=geometry[24] || frames!=QUANTUM || bank>1 || !split || split>=LAYERS) return;
    Job *job=&s->job[bank];
    const int32_t *w;
    int32_t *storage, *x;
    if (!suffix) {
        if (p[6] || model!=s->selected) s->age=0;
        s->selected=model;
        job->age=s->age;
        if (s->age<1200) s->age+=frames;
        storage=s->history;
        x=storage+3*(BLOCK+(job->age ? s->pos[0] : 0));
        w=(const int32_t *)geometry-MODEL_WORDS*(model+1);
        llfx_volume_set(&s->in_gain,p[1]);
        for (unsigned f=0;f<frames;++f) {
            int32_t u=(int32_t)(llfx_mono(pcm+2*f)*(.125f*llfx_volume_tick(&s->in_gain)));
            job->input[f]=u;
            for (int c=0;c<3;++c) {
                job->sum[3*f+c]=0;
                x[3*f+c]=(int32_t)(((int64_t)u*w[c])>>24);
            }
        }
        w+=3;
    } else {
        storage=job->storage;
        w=job->weights;
        x=storage+3*(BLOCK+(job->age ? s->pos[split] : 0));
        for (unsigned i=0;i<3*frames;++i) x[i]=job->q[i];
    }
    for (int l=suffix ? (int)split : 0; l<(suffix ? LAYERS+1 : (int)split); ++l) {
        int head=l==LAYERS;
        int k=head ? 16 : (l==14 || l==15 ? 15 : 6);
        int dilation=geometry[l], look=(k-1)*dilation;
        int len=(look+BLOCK+7)&~7;
        // A zero prefix masks pre-switch history, including taps crossing frame
        // zero. The mirror keeps each input/output block physically contiguous.
        int32_t *ring=storage+3*BLOCK;
        int at=job->age ? s->pos[l] : 0, end=at+(int)frames;
        int32_t *next=ring+3*(len+8);
        if (end>len) {
            for (int i=0; i<3*(end-len); ++i) ring[i]=ring[3*len+i];
        }
        if (at<3) {
            for (int i=0; i<9; ++i) ring[3*len+i]=ring[i];
        }
        s->pos[l]=end>=len ? end-len : end;
        const int32_t *tap[16];
        for (int i=0, delay=look; i<k; ++i, delay-=dilation) {
            int t=at-delay;
            if (delay>job->age) {
                t=(int)job->age-delay;
                if (t < -BLOCK) t=-BLOCK;
            } else if (t<0) t+=len;
            tap[i]=ring+3*t;
        }
        Dot j={w,tap,k,job->input,job->z,head ? 1 : 3,(int)frames/4,ring+3*len,-12*len};
        if (head) {
            pxn_rdl16_asm(&j);
            w+=2+3*k;
        } else {
            if (k==6) pxn_rdm6_asm(&j);
            else pxn_rdm15_asm(&j);
            w+=3*(2+3*k);
            int32_t *out=(!suffix && l+1==(int)split) ? job->q : next+3*(BLOCK+(job->age ? s->pos[l+1] : 0));
            if (l==LAYERS-1) {
                // Only the accumulated head feeds the output convolution.
                for (unsigned i=0; i<3*frames; ++i) {
                    int32_t z=job->z[i];
                    int32_t a=z<0 ? (int32_t)(((int64_t)z*42949673)>>32) : z;
                    out[i]=(uint32_t)job->sum[i]+(uint32_t)a;
                }
            } else {
                Post post={job->z,x,12,0,job->sum,out,(int)frames,w};
                pxn_post5_asm(&post);
            }
            w+=12;
            x=out;
        }
        storage=next;
    }
    if (!suffix) { job->storage=storage; job->weights=w; return; }
    llfx_volume_set(&s->out_gain,p[2]);
    union {int32_t word; float scale;} scale={*w};
    for (unsigned f=0; f<frames; ++f) {
        float y=(job->z[3*f]*(8.f*llfx_volume_tick(&s->out_gain)))*scale.scale;
        pcm[2*f]=pcm[2*f+1]= y>=8388607.f ? 8388607 : y<=-8388608.f ? -8388608 : (int32_t)y;
    }
}
_Static_assert(sizeof(Nam)==89452, "LLFX state reservation");
