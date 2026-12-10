// SPDX-License-Identifier: GPL-3.0-only
#include "llfx.h"

// Fixed cost per call. At 360 MHz it exceeds the DMA8 deadline and fits DMA16.
void llfx_process(void *state,const uint8_t *params,int32_t *pcm,unsigned frames)
{
    if (params[0])
        for (unsigned i=0;i<11000;++i) __asm__ volatile ("nop" ::: "memory");
}
