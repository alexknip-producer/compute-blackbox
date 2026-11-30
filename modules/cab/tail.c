// SPDX-License-Identifier: GPL-3.0-only
#include "split.h"
#include "ir_convolver.h"

typedef struct {
    IrWork work;
    IrTail tail;
} CabinetTail;
_Static_assert(sizeof(CabinetTail) <= 51456, "CAB tail exceeds the manifest");

void llfx_tail(void *state, const LlfxTailJob *job)
{
    CabinetTail *s = state;
    IrKernel ir = ir_kernel(job->resource, job->constants);
    if (!ir.large) {
        if (job->end == 4)
            for (unsigned i = 0; i < 2 * IR_BLOCK; ++i)
                job->output[i] = 0;
        return;
    }
    if (!job->begin)
        ir_tail_start(&s->tail, &s->work, ir, job->input, job->reset);
    ir_tail_accumulate(&s->tail, &s->work, ir, (ir.large * job->end + 3) / 4);
    if (job->end == 4)
        ir_tail_finish(&s->tail, &s->work, ir, job->output);
}
