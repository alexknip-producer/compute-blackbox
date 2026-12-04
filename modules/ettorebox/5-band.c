// SPDX-License-Identifier: GPL-3.0-or-later
// EttoreBox rc_eq, PX_EQ_5BAND. Shelf ends and three Q=1 peaks.
#include "dsp.h"

typedef struct {
    px_bq band[5];
    uint8_t active[5], count, initialized, last[5];
} px_engine;

INLINE void configure(px_engine *e, const uint8_t *q)
{
    e->count = 0;
    for (int i = 0; i < 5; ++i) {
        if (q[i] != 50) e->active[e->count++] = i;
        if (e->initialized && q[i] == e->last[i]) continue;
        px_bq *b = e->band + i;
        float db = (f01(q[i]) - .5f) * 24.f;
        if (q[i] == 50)
            bq_reset(b);
        else if (i == 0)
            bq_lowshelf(b, 48000.f, 100.f, db);
        else if (i == 4)
            bq_highshelf(b, 48000.f, 6000.f, db);
        else
            bq_peak(b, 48000.f, i == 1 ? 400.f : i == 2 ? 1000.f : 2500.f, 1.f, db);
    }
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    for (int i = 0; i < e->count; ++i)
        x = bq_run(&e->band[e->active[i]], x);
    return x;
}

#define BEFORE_BLOCK(e,q) do { if (!(e)->count) return; } while (0)
#define CONTROL_COUNT 5
#define OUTPUT_GAIN 1.f
#define DRY_SIDE_GAIN (e->count ? 0.f : 1.f)
#include "process.h"
