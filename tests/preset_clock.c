// SPDX-License-Identifier: GPL-3.0-only
// Exercise the production PLL transaction with independent crystal/core
// counters, including a PLL whose readback changes but output never locks.
#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>

static unsigned pll=0x0750310c, ctl=2, debug, cycles, ticks, stuck;
static unsigned cache_reg=0x4300, sfc_reg=0x301, unlock=1, irq, busy, online=1, supply=11;
static int active_mode=-1;
static unsigned clock_actual_mhz, clock_domain=360;
static const char *clock_notice;
static unsigned *reg(unsigned addr)
{
    switch (addr) {
    case 0x119ac: return &pll;
    case 0x119a8: return &ctl;
    case 0x1eee344: return &debug;
    case 0x1eee218: return &cycles;
    default: assert(0); return 0;
    }
}
static unsigned fm1_ticks(void)
{
    // Advance an integral number of cycles at either clock.
    if (debug&7) cycles+=((pll&4095)==295 && !stuck) ? 33 : 30;
    return ticks+=2;
}
static void fm1_irq_off(void) { assert(!irq); irq=1; }
static void fm1_irq_on(void) { assert(irq); irq=0; }
static unsigned fm1_vdc14(void) { return 3; }
static unsigned fm1_sysvdd(void) { return supply; }
static int worker_online(void) { return online; }
static int worker_busy(void) { return busy; }
static void fl_csync(void) { assert(irq); }
#define RAMINL static inline
#define RAMFN
#define FL_FAR(fn) fn
#define REG32(a) (*reg(a))
#define CACHE_CON cache_reg
#define SFC_CON sfc_reg
#define FM1_DBG_WR_EN unlock
#define FM1_TICKS_PER_US 24u
#define T4_CNT fm1_ticks()
#include "../firmware/hardware/preset_clock.h"

int main(void)
{
    clock_inspect();
    assert(clock_actual_mhz==360 && !clock_notice);
    for (unsigned i=0;i<40;++i) {
        unsigned target=i%2 ? 360 : 396;
        preset_clock_set(target);
        assert(!clock_notice && clock_actual_mhz==target && clock_domain==target);
        assert((pll&4095)==(target==396 ? 295u : 268u));
        assert(cache_reg==0x4300 && sfc_reg==0x301 && !irq && !debug);
    }
    active_mode=1;
    preset_clock_set(396);
    assert(clock_notice==clock_errors[CLOCK_BUSY] && (pll&4095)==268);
    active_mode=-1; busy=1;
    preset_clock_set(396);
    assert(clock_notice==clock_errors[CLOCK_BUSY]);
    busy=0; online=0; preset_clock_set(396);
    assert(clock_notice==clock_errors[CLOCK_BUSY]);
    online=1; supply=10; preset_clock_set(396);
    assert(clock_notice==clock_errors[CLOCK_SUPPLY]);
    supply=11; cache_reg=0x300; preset_clock_set(396);
    assert(clock_notice==clock_errors[CLOCK_CACHE] && cache_reg==0x300);
    cache_reg=0x4300; sfc_reg|=1u<<31; preset_clock_set(396);
    assert(clock_notice==clock_errors[CLOCK_SFC] && cache_reg==0x4300);
    sfc_reg=0x301; stuck=1; preset_clock_set(396);
    assert(clock_notice==clock_errors[CLOCK_VERIFY] && clock_actual_mhz==360 && (pll&4095)==268);
    assert(sfc_reg==0x301 && cache_reg==0x4300 && !irq);
    stuck=0; preset_clock_set(396);
    assert(clock_notice && clock_domain==360);
    clock_guard.state=OC_PENDING; clock_inspect(); preset_clock_set(396);
    assert(clock_notice && clock_domain==360);
    clock_inspect(); preset_clock_set(396); ticks+=24000000; clock_healthy();
    assert(!clock_notice && !clock_guard.state && clock_actual_mhz==396);
    ctl=0; preset_clock_set(360);
    assert(clock_notice==clock_errors[CLOCK_TREE] && (pll&4095)==295);
    puts("PASS PLL2 register model: independent MHz, 40 recalls, busy/rail/timeout/lock faults, stock rollback and reset recovery");
}
