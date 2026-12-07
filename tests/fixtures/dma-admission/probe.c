// SPDX-License-Identifier: GPL-3.0-only
#include "llfx.h"

void llfx_process(void *state,const uint8_t *p,int32_t *pcm,unsigned frames)
{
    unsigned *age=state;
    *age+=frames;
    // The isolated profiler also tries maximum controls. In the passing
    // case this is much more expensive than the saved setting.
    unsigned spins=p[0] ? 140000 : 48;
    if (LLFX_TEST_OVERLOAD && *age>12500) spins=20500;
    for (unsigned i=0;i<spins;++i) __asm__ volatile("nop" ::: "memory");
    // Make it possible to spot a trial state leak after publication.
    pcm[0]+=(int32_t)(*age&31);
}
