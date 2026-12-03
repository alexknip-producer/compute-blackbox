// SPDX-License-Identifier: GPL-3.0-only
// Transition, fault and early-boot records. No background work when the radio is off.
typedef struct {
    uint32_t online, retirement, barred, request, complete, rejected;
    uint32_t fault_count, fault_cpu, dbg, emu, pc, sp;
    uint32_t phase, frames, original_frames, fatal, fatal_pc, fatal_sp, fatal_dbg, fatal_emu;
    uint32_t reset_p33, reset_soc, watchdog;
} BtCpu;
enum { BT_PAUSE=1,BT_HOLD,BT_RF,BT_WAKE,BT_RESUME,BT_RUNNING,BT_RELEASE,BT_ARM };
static volatile struct {
    uint32_t phase, original, baseline, valid, published;
    BtCpu last[2], prior;
} bt_cpu __attribute__((section(".noinit")));

static unsigned bt_frames(void)
{
    return active_mode>=0 && active_mode<MODE_COUNT ? modes[active_mode].frames : 0;
}

static BtCpu bt_cpu_read(void)
{
    fm1_cpu1_sync();
    int retired=fm1_cpu1_gave_up==FM1_CPU1_LATE || fm1_cpu1_gave_up==FM1_CPU1_FAULT ||
                fm1_cpu1_gave_up==FM1_CPU1_MISREAD;
    BtCpu d={.online=fm1_cpu1_on,.retirement=fm1_cpu1_gave_up,.barred=fm1_cpu1_barred(),
        .request=retired ? fm1_cpu1_retired_req : fm1_cpu1_mb.request,
        .complete=retired ? fm1_cpu1_retired_cmp : fm1_cpu1_mb.complete,.rejected=fm1_cpu1_mb.rejected,
        .fault_count=fm1_cpu1_fault.count,.phase=bt_cpu.phase,.frames=bt_frames(),.original_frames=bt_cpu.original};
    if (d.fault_count) {
        d.fault_cpu=fm1_cpu1_fault.cpu; d.dbg=fm1_cpu1_fault.dbg; d.emu=fm1_cpu1_fault.emu;
        d.pc=fm1_cpu1_fault.pc; d.sp=fm1_cpu1_fault.sp;
    }
    if (fm1_crash.magic==FM1_CRASH_MAGIC && fm1_crash.count!=bt_cpu.baseline) {
        d.fatal=fm1_crash.count; d.fatal_pc=fm1_crash.pc; d.fatal_sp=fm1_crash.sp;
        d.fatal_dbg=fm1_crash.dbg; d.fatal_emu=fm1_crash.emu;
    }
    return d;
}

void bt_cpu_checkpoint(void)
{
    if (bt_active_cookie!=BT_ACTIVE_COOKIE) return;
    unsigned sequence=bt_cpu.published;
    BtCpu sample=bt_cpu_read(); // Allow ALNK during the periodic mailbox and crash-register reads.
    unsigned ie=fm1_icfg() & 0x200u;
    fm1_irq_off();
    if (bt_cpu.published==sequence) {
        bt_cpu.last[(sequence+1)&1u]=sample;
        fm1_cpu1_sync();
        bt_cpu.published=sequence+1;
    }
    if (ie) fm1_irq_on();
}

static void bt_cpu_capture(void)
{
    bt_cpu.prior=bt_cpu.last[bt_cpu.published&1u];
    bt_cpu.valid=BT_ACTIVE_COOKIE;
}

void bt_cpu_fault_snapshot(void)
{
    bt_cpu_checkpoint();
    bt_cpu_capture();
}

static void bt_cpu_begin(void)
{
    bt_cpu.phase=BT_PAUSE;
    bt_cpu.original=bt_frames();
    bt_cpu.baseline=fm1_crash.magic==FM1_CRASH_MAGIC ? fm1_crash.count : 0;
}

// A nonce returned by an actual SRAM job verifies the existing dispatcher
// without resetting the core, its mailbox sequence, or its protection state.
static volatile uint32_t bt_echo __attribute__((section(".ble.core")));
static void __attribute__((section(".c1_text"),noinline)) bt_cpu_echo(uint32_t nonce)
{
    bt_echo=nonce;
    fm1_cpu1_sync();
}

static int bt_cpu_handshake(void)
{
    fm1_cpu1_check();
    if (!worker_online() || worker_busy() || fm1_cpu1_barred()) return 0;
    uint32_t nonce=fm1_cpu1_mb.request+1u;
    bt_echo=~nonce;
    return fm1_cpu1_run(bt_cpu_echo,nonce) && !fm1_cpu1_wait() && bt_echo==nonce;
}
