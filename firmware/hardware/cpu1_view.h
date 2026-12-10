// SPDX-License-Identifier: GPL-3.0-only
// Foreground CPU Usage pages. Polling, formatting and the stack watermark
// scan stay out of the audio IRQ and the CPU1 mailbox loop.
static __attribute__((noinline,minsize)) void cpu1_values(unsigned row,const char *label,unsigned a,unsigned b,int hex)
{
    char buf[40], *end=buf;
    while (*label) *end++=*label++;
    *end++=' ';
    if (hex) { hex_word(end,a); end+=8; }
    else end=number(end,a);
    *end++='/';
    if (hex) { hex_word(end,b); end[8]=0; }
    else number(end,b);
    line(row,buf,SMALL,WHT,BLK);
}

static __attribute__((noinline,minsize)) void cpu1_view(void)
{
    static const char *const titles[]={"","CPU1 / BOOT","NAM / BEFORE","NAM / AFTER",
        "NAM / RUN FAULT","CPU1 / LIVE","CPU1 / EXCEPTION","NAM / LAYERS",
        "NAM / SRAM","CPU1 / RETIRE","NAM / FAULT TIMING","KEEP LAST STATE","DMA RECOVERY","DMA TRIAL"};
    line(0,titles[cpu_diag_page],NAME,YEL,BLK);
    if (cpu_diag_page<=5) {
        fm1_irq_off();
        Cpu1Snapshot s=cpu_diag_page==1 ? cpu1_boot : cpu_diag_page==2 ? cpu1_before :
                       cpu_diag_page==3 ? cpu1_after : cpu_diag_page==4 ? cpu1_trip : cpu1_snapshot();
        fm1_irq_on();
        if (!s.status) {line(1,"No event this boot",MEDIUM,UI_DIM,BLK); return;}
        line(1,cpu_diag_page==3 ? nam_activation : cpu_diag_page==4 ? cpu1_trip_reason : s.status,MEDIUM,WHT,BLK);
        if (cpu_diag_page==3 || cpu_diag_page==4) line(2,s.status,SMALL,WHT,BLK);
        else cpu1_values(2,"Jobs / rejected",s.jobs,s.rejected,0);
        cpu1_values(3,"Request / done",s.request,s.complete,0);
        cpu1_values(4,"Ready / barred",s.ready,s.barred,0);
        if (cpu_diag_page==5 && fm1_cpu1_gave_up!=FM1_CPU1_BARRED)
            cpu1_values(5,"Stack B used/limit",fm1_cpu1_stack_used(),FM1_CPU1_USTACK_WORDS*4-256,0);
    } else if (cpu_diag_page==6) {
        worker_sync();
        if (!fm1_cpu1_fault.count) { line(1,"No exception this boot",MEDIUM,UI_DIM,BLK); return; }
        cpu1_values(1,"Core / faults",fm1_cpu1_fault.cpu,fm1_cpu1_fault.count,0);
        cpu1_values(2,"PC/SP",fm1_cpu1_fault.pc,fm1_cpu1_fault.sp,1);
        cpu1_values(3,"DBG/EMU1",fm1_cpu1_fault.dbg,fm1_cpu1_fault.emu1,1);
        cpu1_values(4,"Req/done",fm1_cpu1_fault.req,fm1_cpu1_fault.cmp,0);
        cpu1_values(5,"RETS/job",fm1_cpu1_fault.rets,fm1_cpu1_fault.fn,1);
    } else if (cpu_diag_page==7) {
        line(1,nam_lane.owner ? "NAM active" : "NAM idle",MEDIUM,WHT,BLK);
        unsigned split=nam_lane.split;
        cpu1_values(2,"Layers C0/C1",split,split ? 23-split : 0,0);
        cpu1_values(3,"C0/C1 ticks",nam_lane.prefix_ticks,nam_lane.tail_ticks,0);
        cpu1_values(4,"Jobs / misses",nam_lane.jobs,nam_lane.misses,0);
        cpu1_values(5,"Quantum/budget",nam_lane.quantum_ticks,4000,0);
    } else if (cpu_diag_page==8) {
        if (!cpu1_before.status) { line(1,"No NAM attempt",MEDIUM,UI_DIM,BLK); return; }
        line(1,nam_activation,MEDIUM,WHT,BLK);
        cpu1_values(2,"CRC/model",nam_image_crc,nam_model_index,1);
        cpu1_values(3,"Entry/state",nam_entry_addr,nam_state_addr,1);
        cpu1_values(4,"Image/state B",nam_image_bytes,nam_state_size,0);
        cpu1_values(5,"Pool sizes B",FX_POOL_BYTES,sizeof fx_state_pool,0);
    } else if (cpu_diag_page==9) {
        if (!fm1_cpu1_gave_ms) { line(1,"No retirement this boot",MEDIUM,UI_DIM,BLK); return; }
        line(1,worker_unavailable_reason(),MEDIUM,WHT,BLK);
        cpu1_values(2,"Req/done",fm1_cpu1_retired_req,fm1_cpu1_retired_cmp,0);
        cpu1_values(3,"At ms / reason",fm1_cpu1_gave_ms,fm1_cpu1_gave_up,0);
        cpu1_values(4,"Rejected/misread",fm1_cpu1_mb.rejected,fm1_cpu1_mb.misread,0);
    } else if (cpu_diag_page==12) {
        unsigned qualified=0;
        for (unsigned j=1;observing && j<=5 && !qualified;++j) {
            unsigned i=latency_modes[j],bit=1u<<i;
            if (!((observing->faults|observing->budget)&bit) &&
                (observing->qualified&bit || observing->clean[i]==SHORT_PROVEN_BLOCKS))
                qualified=modes[i].frames;
        }
        cpu1_values(1,"Now / req",active_mode<0 ? 0 : dma.mode->frames,dma_recovery.requested,0);
        cpu1_values(2,"Stable / min",dma_recovery.stable,qualified,0);
        cpu1_values(3,"Miss / pend",runtime_deadline_misses,dma_recovery.pending,0);
        line(4,dma_recovery.transition ? dma_recovery.transition : "Startup",SMALL,WHT,BLK);
        line(5,dma_recovery.pending && dma_recovery.blocked ? dma_recovery.blocked : adaptive_reason,SMALL,WHT,BLK);
    } else if (cpu_diag_page==13) {
        static const char *const result[]={"Skipped","No RAM","Worker","Start","Fault","Timeout","Budget","Passed"};
        for (unsigned j=1;j<=5;++j) {
            unsigned i=latency_modes[j];
            char row[32]="DMA";
            char *end=number(row+3,modes[i].frames);
            *end++=' ';
            const char *msg=dma_admission.compatible && !(dma_admission.compatible&(1u<<i)) ? "Size limit" : result[dma_admission.per_mode[i]];
            do { *end++=*msg; } while (*msg++);
            line(j,row,SMALL,WHT,BLK);
        }
    } else if (cpu_diag_page==11) {
        line(1,keep_last_state ? (work_wait ? work_wait : "Checking state") : "Off",SMALL,WHT,BLK);
        if (work_written) {
            char age[24]="Checkpoint ";
            memcpy(number(age+11,(usb_ms-work_written_at)/1000)," s ago",7);
            line(2,age,SMALL,WHT,BLK);
        } else line(2,work_known ? "Checkpoint from Flash" : "No checkpoint this boot",SMALL,UI_DIM,BLK);
        line(3,work_unsaved ? "Preset edits unsaved" : "No unsaved preset edits",SMALL,WHT,BLK);
        line(4,work_restore ? work_restore : "No restore attempted",SMALL,WHT,BLK);
    } else {
        if (!cpu1_trip_reason) {line(1,"No NAM run fault",MEDIUM,UI_DIM,BLK); return;}
        line(1,cpu1_trip_reason,MEDIUM,WHT,BLK);
        cpu1_values(2,"CRC/model",nam_trip.crc,nam_trip.model,1);
        cpu1_values(3,"Layers C0/C1",nam_trip.split,23-nam_trip.split,0);
        cpu1_values(4,"Last C0/C1 ticks",nam_trip.prefix,nam_trip.suffix,0);
        cpu1_values(5,"Jobs / rejected",nam_trip.jobs,cpu1_trip.rejected,0);
    }
}
