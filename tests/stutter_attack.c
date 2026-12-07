// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "../modules/pedal-effects/stutter/stutter.c"

int main(void)
{
    for (unsigned frames=8;frames<=128;frames*=2) {
        for (unsigned mode=0;mode<3;++mode) {
            for (unsigned channel=0;channel<2;++channel) {
                Stutter a={0}, b={0};
                uint8_t port[LLFX_PROCESS_BYTES]={0};
                int32_t x[256], y[256];
                port[0]=4; port[1]=100; port[2]=mode; port[3]=61;
                port[LLFX_BPM]=120;
                for (unsigned i=0;i<frames*2;++i) x[i]=y[i]=(i%2==channel) ? 1000000 : 0;
                port[LLFX_INPUT_ATTACK]=0;
                llfx_process(&a,port,x,frames);
                port[LLFX_INPUT_ATTACK]=255;
                llfx_process(&b,port,y,frames);
                assert(a.phase==b.phase);
                port[LLFX_INPUT_ATTACK]=frames;
                llfx_process(&a,port,x,frames);
                port[LLFX_INPUT_ATTACK]=255;
                llfx_process(&b,port,y,frames);
                if (mode==1) assert(a.phase*2==b.phase/frames);
                else assert(a.phase==b.phase);
                if (mode==2) {
                    ++port[LLFX_RETRIG_SEQ];
                    llfx_process(&a,port,x,frames);
                    assert(a.phase*2==b.phase);
                }
            }
        }
    }
    puts("PASS STUTTER firmware attack, empty event, DMA offsets, OFF/ON/TAP");
}
