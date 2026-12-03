// SPDX-License-Identifier: GPL-3.0-only
#if COMPUTE_SCALE_TRACE
#include "fm1_scale_trace.h"
#endif
// One writer per core. The first three entries on each core survive warm reset.
enum { EX_PER_CORE=3, EX_SLOTS=2*EX_PER_CORE };
typedef struct {
    uint32_t order, stage, boot, ticks, vec, dbg, emu;
    uint32_t frame[26]; // fm1_vec.S, r0..r15 and the ten saved special registers
    uint32_t etm[4], bus[8];
} ExceptionEntry;
typedef struct {
    uint32_t order,r[16],reti,rets,psr,icfg,usp,ssp,sp,pc,etm[4];
} ExceptionPeer;
static volatile struct {
    uint32_t magic, boot, overflow[2];
    ExceptionEntry core[2][EX_PER_CORE];
    ExceptionPeer peer[2];
} exception_log __attribute__((section(".crash.history")));

static void exception_log_boot(unsigned reset)
{
    if (exception_log.magic!=0x45583038u || (reset&1u && !(reset&0x44u))) {
        exception_log.magic=0;
        for (unsigned c=0;c<2;++c) {
            exception_log.overflow[c]=0;
            exception_log.peer[c].order=0;
            for (unsigned i=0;i<EX_PER_CORE;++i) {
                exception_log.core[c][i].order=0;
                exception_log.core[c][i].stage=0;
            }
        }
        exception_log.boot=0;
        exception_log.magic=0x45583038u;
    }
    ++exception_log.boot;
    __asm__ volatile("csync" ::: "memory");
}

// Called with the assembly frame intact, before either kernel acknowledges DBG/EMU.
// Logical clocks preserve observed order without locking a possibly faulted peer.
// Simultaneous claims may tie. Do not invent an ordering for them.
void __attribute__((used,noinline)) fm1_log_exception(const uint32_t *f,const uint32_t *etm)
{
    unsigned ticks=fm1_ticks(), c=fm1_cnum();
#if COMPUTE_SCALE_TRACE
    if (!c && scale_history.live_boot==exception_log.boot && bt_active_cookie==BT_ACTIVE_COOKIE)
        scale_trace_save(1,f[16]);
#endif
    unsigned bank=c*0x200u, order=0, slot=0;
    volatile ExceptionEntry *row=exception_log.core[c];
    for (;slot<EX_PER_CORE && row[slot].order;++slot) order=row[slot].order;
    if (slot==EX_PER_CORE) {exception_log.overflow[c]=1; return;}
    for (unsigned i=0;i<EX_PER_CORE;++i) {
        unsigned peer=exception_log.core[c^1u][i].order;
        if (order<peer) order=peer;
    }
    volatile ExceptionEntry *e=&row[slot];
    e->order=order+1;
    __asm__ volatile("csync" ::: "memory");
    e->ticks=ticks;
    e->boot=exception_log.boot;
    e->vec=(f[19]-(uintptr_t)fm1_fatal_stubs)/6u-1u;
    e->dbg=FM1_DBG_MSG;
    e->emu=*(volatile uint32_t *)(0x1eef0d4u+bank);
    __asm__ volatile("csync" ::: "memory");
    e->stage=1;
    for (unsigned i=0;i<4;++i) e->etm[i]=etm[i];
    for (unsigned i=0;i<26;++i) e->frame[i]=f[i];
    __asm__ volatile("csync" ::: "memory");
    e->stage=2;
    for (unsigned i=0;i<8;++i) e->bus[i]=*(volatile uint32_t *)(0x1eee360u+4*i);
    __asm__ volatile("csync" ::: "memory");
    e->stage=3;
    __asm__ volatile("csync" ::: "memory");

    // Sample the documented debug mirror after committing the local frame.
    // The peer keeps running. Fields are observations from successive reads.
    if (slot || (!c && (*(volatile uint32_t *)0x1eee004u & 10u)!=8u)) return;
    volatile ExceptionPeer *peer=&exception_log.peer[c];
    volatile uint32_t *regs=(volatile uint32_t *)(0x1eef000u+(c^1u)*0x200u);
    for (unsigned i=0;i<16;++i) peer->r[i]=regs[i];
    peer->reti=regs[16]; peer->rets=regs[19]; peer->psr=regs[21];
    peer->icfg=regs[27]; peer->usp=regs[28]; peer->ssp=regs[29];
    peer->sp=regs[30]; peer->pc=regs[31];
    for (unsigned i=0;i<4;++i) peer->etm[i]=regs[0x1c4/4+i];
    __asm__ volatile("csync" ::: "memory");
    peer->order=e->order;
}
