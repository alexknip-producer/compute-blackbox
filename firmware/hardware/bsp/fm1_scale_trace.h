// SPDX-License-Identifier: GPL-3.0-only
#include "../../ble/radio.h"

// Offsets are shared with tools/scale_probe.py. Only CPU0's audio IRQ writes samples.
typedef struct { uint32_t stage,slot,expected,entry,leaving; } ScaleSample;
typedef struct { uint32_t reason,boot,pc; ScaleSample sample; } ScaleReport;
_Static_assert(sizeof(ScaleSample)==20 && sizeof(ScaleReport)==32,"scale diagnostic layout");
volatile ScaleSample scale_sample __attribute__((section(".scale.history")));
static volatile struct {
    uint32_t magic,live_boot;
    ScaleReport first;
} scale_history __attribute__((section(".scale.history")));

static void scale_trace_save(unsigned reason,unsigned pc)
{
    if (scale_history.first.reason || !scale_history.live_boot) return;
    scale_history.first.boot=scale_history.live_boot;
    scale_history.first.pc=pc;
    scale_history.first.sample=scale_sample;
    __asm__ volatile("csync" ::: "memory");
    scale_history.first.reason=reason;
    __asm__ volatile("csync" ::: "memory");
}

static void scale_trace_boot(unsigned reset)
{
    if (scale_history.magic!=0x53433031u || (reset&1u && !(reset&0x44u))) {
        scale_history.first.reason=0;
        scale_history.magic=0x53433031u;
    } else if (bt_active_cookie==BT_ACTIVE_COOKIE) {
        scale_trace_save(2,0); // Warm reset without a committed CPU0 exception.
    }
    scale_history.live_boot=0;
}

static void scale_trace_begin(unsigned boot)
{
    scale_sample.stage=0;
    scale_history.live_boot=boot;
    __asm__ volatile("csync" ::: "memory");
}

// Called with CPU0 IRQs masked for the existing USB report transaction.
static ScaleReport scale_trace_read(void)
{
    if (scale_history.first.reason) return scale_history.first;
    ScaleReport out={.boot=scale_history.live_boot};
    if (out.boot) out.sample=scale_sample;
    return out;
}
