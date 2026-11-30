// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
INLINE void before_block(px_engine *e, const uint8_t *q)
{
    if (q[16]) {
        e->valid = e->dly_w = e->dly_tick = 0;
        e->dly_xa = e->dly_y1 = e->dly_dp = 0.f;
        e->dly_env = e->dly_ph = e->dly_ph2 = 0.f;
        e->dly_len = e->dly_tgt;
        bq_reset(&e->dly_hp);
        bq_reset(&e->dly_lp);
        e->side.cursor = e->side.filled = 0;
    }
}
#define BEFORE_BLOCK before_block
#include "process.h"
