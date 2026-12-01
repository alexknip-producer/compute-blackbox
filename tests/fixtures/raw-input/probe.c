// SPDX-License-Identifier: GPL-3.0-only
#include "llfx.h"

void llfx_process(void *state,const uint8_t *p,int32_t *pcm,unsigned frames)
{
    (void)state;
    unsigned mode=llfx_bits(p,0,2);
    if (mode==2) return;
    const int32_t *raw=llfx_raw_input(p);
    unsigned available=llfx_raw_input_frames(p,frames);
    for (unsigned i=0;i<frames;++i) {
        for (unsigned ch=0;ch<LLFX_RAW_INPUT_CHANNELS;++ch)
            pcm[i*LLFX_RAW_INPUT_CHANNELS+ch]=!mode && i<available ? llfx_raw_input_sample(raw,i,ch) : 0;
    }
}
