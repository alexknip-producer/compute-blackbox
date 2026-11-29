// SPDX-License-Identifier: GPL-3.0-only
// A three-control loader/migration fixture with an easily identifiable output.
#include "llfx.h"
void llfx_process(void *state, const uint8_t *p, int32_t *pcm, unsigned frames)
{
    (void)state;
    (void)p;
    for (unsigned i = 0; i < 2 * frames; ++i) pcm[i] = pcm[i] >> 1;
}
