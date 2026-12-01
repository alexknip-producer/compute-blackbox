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

typedef struct {
    int32_t history[22176];
    int32_t input[BLOCK], z[3*BLOCK], sum[3*BLOCK];
    uint16_t pos[LAYERS+1], age;
    uint8_t selected;
    LlfxVolume in_gain, out_gain;
} Nam;
_Static_assert(sizeof(Nam) == 89236, "LLFX state reservation");

void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    Nam *s = state;
    const uint8_t *geometry = nam_origin()-32;
    unsigned model = p[0];
    if (model >= geometry[24]) return;
    const int32_t *w = (const int32_t *)geometry - MODEL_WORDS*(model+1);
    if (model != s->selected) {
        s->selected = model;
        s->age = 0;
        for (int l=0; l<=LAYERS; ++l) s->pos[l]=0;
    }
    llfx_volume_set(&s->in_gain,p[1]);
    llfx_volume_set(&s->out_gain,p[2]);
    int32_t *storage=s->history;
    int32_t *x=storage+3*(BLOCK+s->pos[0]);
    for (unsigned f=0; f<frames; ++f) {
        int32_t u = (int32_t)(llfx_mono(pcm+2*f)*(.125f*llfx_volume_tick(&s->in_gain)));
        s->input[f]=u;
        for (int c=0; c<3; ++c) {
            x[3*f+c]=(int32_t)(((int64_t)u*w[c])>>24);
            s->sum[3*f+c]=0;
        }
    }
    w+=3;
    for (int l=0; l<=LAYERS; ++l) {
        int head=l==LAYERS;
        int k=head ? 16 : (l==14 || l==15 ? 15 : 6);
        int dilation=geometry[l], look=(k-1)*dilation;
        int len=(look+BLOCK+7)&~7;
        // A zero prefix masks pre-switch history, including taps crossing frame
        // zero. The mirror keeps each input/output block physically contiguous.
        int32_t *ring=storage+3*BLOCK;
        int at=s->pos[l], end=at+(int)frames;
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
            if (delay>s->age) {
                t=(int)s->age-delay;
                if (t < -BLOCK) t=-BLOCK;
            } else if (t<0) t+=len;
            tap[i]=ring+3*t;
        }
        Dot j={w,tap,k,s->input,s->z,head ? 1 : 3,(int)frames/4,ring+3*len,-12*len};
        if (head) {
            pxn_rdl16_asm(&j);
            w+=2+3*k;
        } else {
            if (k==6) pxn_rdm6_asm(&j);
            else pxn_rdm15_asm(&j);
            w+=3*(2+3*k);
            int32_t *out=next+3*(BLOCK+s->pos[l+1]);
            if (l==LAYERS-1) {
                // Only the accumulated head feeds the output convolution.
                for (unsigned i=0; i<3*frames; ++i) {
                    int32_t z=s->z[i];
                    int32_t a=z<0 ? (int32_t)(((int64_t)z*42949673)>>32) : z;
                    out[i]=(uint32_t)s->sum[i]+(uint32_t)a;
                }
            } else {
                Post post={s->z,x,12,0,s->sum,out,(int)frames,w};
                pxn_post5_asm(&post);
            }
            w+=12;
            x=out;
        }
        storage=next;
    }
    if (s->age<1200) s->age+=frames;  // longest lookback is 1195
    union {int32_t word; float scale;} scale={*w};
    for (unsigned f=0; f<frames; ++f) {
        float y=(s->z[3*f]*(8.f*llfx_volume_tick(&s->out_gain)))*scale.scale;
        pcm[2*f]=pcm[2*f+1]= y>=8388607.f ? 8388607 : y<=-8388608.f ? -8388608 : (int32_t)y;
    }
}
