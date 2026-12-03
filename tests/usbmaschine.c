// SPDX-License-Identifier: GPL-3.0-only
#define LLFX_SAMPLE_RATE 48000
#include "../modules/pedal-effects/usbmaschine.c"
#include <stddef.h>
#include <assert.h>

int main(void)
{
    uint8_t p[LLFX_AUX_PORT_BYTES]={0,61,61,100};
    int32_t pcm[16],send[16],ret[16];
    LlfxAuxAudio port={send,ret,1,0};
    UsbInsert s={0};
    llfx_aux_set(p,&port);
    // Opposite signs on the two buses expose exchanged or summed channels.
    static const struct { unsigned mode,mix,valid; int ret_l,ret_r,left,right; } cases[]={
        {0,100,1,-10000,30000,-10000,30000},
        {0,50,1,-10000,30000,5000,10000},
        {0,0,1,-10000,30000,20000,-10000},
        {0,100,1,0,0,0,0},
        {0,100,0,0,0,20000,-10000},
        {2,100,1,-10000,30000,10000,20000},
        {2,100,0,0,0,20000,-10000},
        {1,100,0,0,0,20000,-10000}
    };
    for (unsigned k=0;k<sizeof cases/sizeof *cases;++k) {
        p[0]=cases[k].mode; p[3]=cases[k].mix;
        port.input=cases[k].valid ? ret : NULL;
        for (unsigned block=0;block<16;++block) {
            for (unsigned i=0;i<16;i+=2) {
                pcm[i]=20000; pcm[i+1]=-10000;
                ret[i]=cases[k].ret_l; ret[i+1]=cases[k].ret_r;
            }
            int32_t prior_left=(int32_t)s.previous[0], prior_right=(int32_t)s.previous[1];
            unsigned old_route=s.route;
            llfx_process(&s,p,pcm,8);
            if (!block && old_route && s.route!=old_route) {
                assert(pcm[0]==prior_left && pcm[1]==prior_right);
            }
            port.frame+=8;
        }
        assert(send[14]==20000 && send[15]==-10000);
        assert(pcm[14]==cases[k].left && pcm[15]==cases[k].right);
    }
    return 0;
}
