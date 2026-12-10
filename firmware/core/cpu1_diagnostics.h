// SPDX-License-Identifier: GPL-3.0-only
// CPU0 reads the BSP's existing mailbox. A snapshot never submits or waits for work.
static const char *worker_unavailable_reason(void)
{
    if (fm1_cpu1_fault.count) return "CPU1 exception";
    if (fm1_cpu1_mb.rejected) return "CPU1 mailbox misread";
    switch (fm1_cpu1_gave_up) {
    case FM1_CPU1_BARRED: return "CPU1 barred at boot";
    case FM1_CPU1_SILENT: return "CPU1 boot timeout";
    case FM1_CPU1_LATE: return "CPU1 job timeout";
    case FM1_CPU1_FAULT: return "CPU1 exception";
    case FM1_CPU1_MISREAD: return "CPU1 mailbox misread";
    default: return "CPU1 offline";
    }
}

#if FM1_CPU1_RECORD
typedef struct {
    const char *status;
    unsigned request, complete, jobs, ready, barred, rejected;
} Cpu1Snapshot;
static Cpu1Snapshot cpu1_boot FM1_CPU1_DIAG_STORAGE, cpu1_before FM1_CPU1_DIAG_STORAGE,
                    cpu1_after FM1_CPU1_DIAG_STORAGE, cpu1_trip FM1_CPU1_DIAG_STORAGE;
static const char *cpu1_trip_reason, *nam_activation;
static unsigned cpu_diag_page, nam_image_crc, nam_model_index;
static uintptr_t nam_entry_addr, nam_state_addr;
static unsigned nam_image_bytes, nam_state_size;
static struct {
    unsigned split, model, prefix, suffix, crc, jobs;
} nam_trip FM1_CPU1_DIAG_STORAGE;
enum { CPU_DIAG_PAGES=14 };

static Cpu1Snapshot cpu1_snapshot(void)
{
    worker_sync();
    return (Cpu1Snapshot){
        worker_online() ? "CPU1 online" : worker_unavailable_reason(),
        fm1_cpu1_mb.request, fm1_cpu1_mb.complete, fm1_cpu1_mb.jobs,
        fm1_cpu1_mb.ready, fm1_cpu1_barred(), fm1_cpu1_mb.rejected
    };
}
#endif
