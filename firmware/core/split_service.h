// SPDX-License-Identifier: GPL-3.0-only
// Foreground only. NOR access uses the same Soft Mute and quiescent worker
// protocol as module loading. The ISR never reads Flash or allocates.
static void split_service(void)
{
    static FxInstance *checked_owner;
    static unsigned checked_slot, checked_revision;
    FxInstance *inst=spl.owner;
    if (!inst && !spl.state && !spl.job_owner) { checked_owner=0; return; }

    fm1_irq_off();
    split_reap();
    if (!spl.long_on && !spl.running) {
        spl.state=0;
        spl.state_size=0;
    }
    fm1_irq_on();
    if (!inst) { checked_owner=0; return; }

    const uint8_t *d=split_desc(inst);
    unsigned slot=fx_get(inst,d[12]);
    if (checked_owner!=inst || checked_slot!=slot || checked_revision!=library.revision) {
        checked_owner=inst;
        checked_slot=slot;
        checked_revision=library.revision;
        unsigned i=0;
        while (i<STORE_SLOTS && (library.entries[i].kind!=STORE_IR ||
               library.entries[i].id!=slot+1)) ++i;
        if (i==STORE_SLOTS || !store_ready) {
            fm1_irq_off();
            if (spl.bound) split_epoch();
            spl.bound=spl.long_on=0;
            fm1_irq_on();
            adaptive_notice("CAB IR missing");
            return;
        }
        if (!spl.bound || spl.ir_slot!=slot || spl.ir_generation!=library.entries[i].generation) {
            int mode=park_preset_audio();
            if (mode==-2) { adaptive_notice("CAB IR busy"); return; }
            split_reap();
            unsigned rc=store_file(i,split_memory()->ir,0);
            spl.bound=!rc;
            spl.ir_slot=slot;
            spl.ir_generation=library.entries[i].generation;
            split_epoch();
            if (rc) {
                spl.long_on=0;
                store_damaged[i]=rc==FX_DAMAGED;
                adaptive_notice("CAB IR load failed");
            }
            store_resume_audio(mode);
        }
    }

    unsigned want=fx_get(inst,d[13]) && spl.bound;
    if (want && (!worker_online() || spl.strikes>=3 || spl.late_phases>=3)) {
        adaptive_notice(worker_online() ? "CAB short: deadline" : "CAB short: CPU1 off");
        fm1_irq_off();
        fx_put(inst->image,inst->value,d[13],0);
        fm1_irq_on();
        want=0;
    }
    if (want==spl.long_on) return;
    if (!want) {
        fm1_irq_off();
        split_tail_epoch();
        spl.long_on=0;
        fm1_irq_on();
        return;
    }
    if (spl.running) return;
    unsigned size=fx_u32(d+4);
    uint8_t *state=fx_room(&fx_live,size,1);
    if (!state) {
        fm1_irq_off();
        fx_put(inst->image,inst->value,d[13],0);
        fm1_irq_on();
        adaptive_notice("CAB short: DSP RAM");
        return;
    }
    memset(state,0,size);
    fm1_irq_off();
    split_tail_epoch();
    spl.state=state;
    spl.state_size=size;
    spl.long_on=1;
    fm1_irq_on();
}
