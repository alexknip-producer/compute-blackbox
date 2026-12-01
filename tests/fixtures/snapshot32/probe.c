// SPDX-License-Identifier: GPL-3.0-only
#include "llfx.h"

void llfx_process(void *state,const uint8_t *p,int32_t *pcm,unsigned frames)
{
    (void)state;
    // Transparent at 255. Produces a measurable value at intermediate settings.
    unsigned gain=llfx_bits(llfx_parameter_data(p),239,8);
    for (unsigned i=0;i<2*frames;++i) pcm[i]=(pcm[i]>>8)*(int32_t)(gain+(gain==255));
}
