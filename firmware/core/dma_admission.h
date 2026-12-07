// SPDX-License-Identifier: GPL-3.0-only
// Foreground transaction. Backups occupy free LLFX pool space only while the
// edit runs. RNG, delay lines and envelopes resume from real audio history.
static unsigned __attribute__((noinline,minsize))
probe_route(const FxSetup *next, const EffectRoute *route, DmaDecision *decision)
{
    enum { WARM_FRAMES=12000, TEST_FRAMES=6144, TIMEOUT_US=500000 };
    unsigned mode=decision->probe_mode, services=decision->key.services;
    int previous=active_mode;
    dma_admission.attempts++;
    dma_admission.frames=modes[mode].frames;
    dma_admission.peak=dma_admission.interval=dma_admission.faults=dma_admission.blocks=0;
    dma_admission.result=PROBE_RESOURCES;
    // A different SPL1 binding requires the normal foreground IR loader.
    if (spl.long_on || spl.running) {
        adaptive_notice("DMA trial: resource bound");
        return FX_MODE;
    }
    for (unsigned i=0;i<FX_SLOTS;++i)
        if ((next->enabled&(1u<<i)) && split_effect(next->slot[i]) &&
            (next->slot[i]!=spl.owner || !spl.bound ||
             fx_get(next->slot[i],split_desc(next->slot[i])[12])!=spl.ir_slot)) {
            adaptive_notice("DMA trial: resource bound");
            return FX_MODE;
        }

    uint32_t old=0, touched=sync_tail_plan(next);
    for (unsigned i=0;i<FX_SLOTS;++i) {
        if (fx_live.slot[i]) old|=1u<<(fx_live.slot[i]-fx_instances);
        if (next->enabled&(1u<<i)) touched|=1u<<(next->slot[i]-fx_instances);
    }
    old|=sync_tails.ringing;
    if (wet.owner) old|=1u<<(wet.owner-fx_instances);
    if (wet.owner && !wet_requested(next)) touched|=1u<<(wet.owner-fx_instances);
    unsigned bytes=0;
    for (uint32_t mask=old&touched;mask;mask&=mask-1)
        bytes+=fx_state_bytes(fx_instances[__builtin_ctz(mask)].image);
    uint8_t *backup=bytes ? fx_find_room(next,bytes,1,1) : NULL;
    if (bytes && !backup) backup=fx_find_room(next,bytes,0,1);
    if (bytes && !backup) {
        dma_admission.result=PROBE_NO_SCRATCH;
        adaptive_notice("DMA trial: no rollback RAM");
        return FX_MODE;
    }

    EffectRoute previous_route=guitar_route;
    unsigned previous_services=adaptive_services;
    fm1_irq_off();
    if (services!=requested_services()) {
        fm1_irq_on();
        return FX_MODE;
    }
    staged_graph=next;
    adaptive_busy=1; // reject new USB Audio alternates for the whole transaction
    fm1_irq_on();
    if (!drain_and_stop()) {
        dma_admission.result=PROBE_START;
        goto resume;
    }
    if (services!=requested_services()) goto resume;
    if (worker_busy() && fm1_cpu1_wait()) goto resume;

    FxInstance saved[FX_BANKS];
    memcpy(saved,fx_instances,sizeof saved);
    __typeof__(sync_tails) saved_tails=sync_tails;
    unsigned saved_quiet[FX_BANKS];
    memcpy(saved_quiet,sync_quiet,sizeof saved_quiet);
    SplitLane saved_split=spl;
    __typeof__(nam_lane) saved_nam=nam_lane;
    __typeof__(wet) saved_wet=wet;
    WetBank saved_wet_banks[WET_BANKS];
    int test_wet=wet.owner || wet_requested(next);
    if (test_wet) memcpy(saved_wet_banks,wet_banks,sizeof saved_wet_banks);
    SmartGate saved_gate=gate;
    __typeof__(attack_detector) saved_attack=attack_detector;
    __typeof__(auto_tap) saved_tap=auto_tap;
    uint32_t saved_frame=clock_frame, saved_phase=clock_phase;
    int saved_scene_arm=scene_arm, saved_scene_left=scene_left, saved_quiet_frames=llp_quiet_frames;
    int32_t saved_scene_last[2], saved_scene_delta[2], saved_tuner_last[2];
    memcpy(saved_scene_last,scene_last,sizeof saved_scene_last);
    memcpy(saved_scene_delta,scene_delta,sizeof saved_scene_delta);
    memcpy(saved_tuner_last,tuner_output_last,sizeof saved_tuner_last);
    unsigned saved_onset=input_onset, saved_level=tuner_level;
    uint8_t *buffer=backup;
    for (uint32_t mask=old&touched;mask;mask&=mask-1) {
        FxInstance *inst=fx_instances+__builtin_ctz(mask);
        unsigned size=fx_state_bytes(inst->image);
        if (size) { memcpy(buffer,inst->state,size); buffer+=size; }
    }

    guitar_route=*route;
    adaptive_services=services;
    sync_tail_commit(next);
    wet_commit(next);
    unsigned wet_misses=wet.misses, nam_misses=nam_lane.misses;
    scene_arm=scene_left=0;
    admission_frame=1;
    AudioStats *stats_at_mode=stats+mode;
    unsigned faults=stats_at_mode->faults;
    dma_admission.result=PROBE_START;
    if (start_audio(mode)) {
        uint32_t start=fm1_ticks();
        unsigned measured=0, peak=0, window=0, warm_peak=0;
        dma_admission.result=PROBE_TIMEOUT;
        while (fm1_ticks()-start<TIMEOUT_US*FM1_TICKS_PER_US) {
            fm1_irq_off();
            unsigned frames=admission_frame-1;
            unsigned now_blocks=stats_at_mode->transfers;
            unsigned service=dma_meter.last_service, period=dma_meter.block_window;
            unsigned prior=dma_meter.previous_service;
            if (dma_meter.peak>warm_peak) warm_peak=dma_meter.peak;
            fm1_irq_on();
            if (stats_at_mode->faults!=faults || nam_lane.misses!=nam_misses || wet.misses!=wet_misses) break;
            if (frames<WARM_FRAMES || !period || now_blocks==measured) continue;
            measured=now_blocks;
            if (service>peak) peak=service;
            if (prior>peak) peak=prior;
            if (!window || period<window) window=period;
            dma_admission.peak=peak>warm_peak ? peak : warm_peak;
            dma_admission.interval=window;
            dma_admission.blocks++;
            if (dma_admission.blocks*modes[mode].frames<TEST_FRAMES) continue;
            dma_admission.result=dma_admission.peak<=window*MINIMAL_DSP_LIMIT/100 ?
                PROBE_ACCEPTED : PROBE_OVER_BUDGET;
            break;
        }
        stop_audio();
    }
    int worker_fault=worker_busy() && fm1_cpu1_wait();
    admission_frame=0;
    dma_admission.faults=stats_at_mode->faults-faults+
        (nam_lane.misses-nam_misses)+(wet.misses-wet_misses)+worker_fault;
    if (dma_admission.faults) dma_admission.result=PROBE_FAULT;

    // Restore after stopping ALNK. The trial signal never enters a real DSP
    // history, including on success. A fresh instance starts at zero as usual.
restore:
    memcpy(fx_instances,saved,sizeof saved);
    sync_tails=saved_tails;
    spl=saved_split;
    nam_lane=saved_nam;
    wet=saved_wet;
    if (test_wet) memcpy(wet_banks,saved_wet_banks,sizeof saved_wet_banks);
    memcpy(sync_quiet,saved_quiet,sizeof saved_quiet);
    gate=saved_gate;
    attack_detector=saved_attack;
    auto_tap=saved_tap;
    clock_frame=saved_frame; clock_phase=saved_phase;
    scene_arm=saved_scene_arm; scene_left=saved_scene_left;
    llp_quiet_frames=saved_quiet_frames;
    memcpy(scene_last,saved_scene_last,sizeof saved_scene_last);
    memcpy(scene_delta,saved_scene_delta,sizeof saved_scene_delta);
    memcpy(tuner_output_last,saved_tuner_last,sizeof saved_tuner_last);
    input_onset=saved_onset; tuner_level=saved_level;
    buffer=backup;
    for (uint32_t mask=touched;mask;mask&=mask-1) {
        unsigned i=__builtin_ctz(mask);
        FxInstance *inst=fx_instances+i;
        unsigned size=fx_state_bytes(inst->image);
        if (!size) continue;
        if (old&(1u<<i)) { memcpy(inst->state,buffer,size); buffer+=size; }
        else memset(inst->state,0,size);
    }
    if (dma_admission.result==PROBE_ACCEPTED) {
        // Resume at the qualified size. Run a fresh muted hardware startup
        // against real input before publishing the edit and re-enabling sound.
        if (start_audio(mode)) {
            fm1_irq_off();
            GraphTiming *record=timing_for(&decision->key);
            record->qualified=mode+1;
            if (record->demand[mode]<dma_admission.peak) record->demand[mode]=dma_admission.peak;
            if (!record->window[mode] || record->window[mode]>dma_admission.interval)
                record->window[mode]=dma_admission.interval;
            decision->mode=mode;
            decision->headroom=100-100*dma_admission.peak/dma_admission.interval;
            decision->reason="DMA trial passed";
            return FX_OK;
        }
        dma_admission.faults=stats_at_mode->faults-faults;
        if (worker_busy() && fm1_cpu1_wait()) ++dma_admission.faults;
        dma_admission.result=dma_admission.faults ? PROBE_FAULT : PROBE_START;
        goto restore;
    }
    if (dma_admission.result==PROBE_FAULT || dma_admission.result==PROBE_OVER_BUDGET) {
        fm1_irq_off();
        GraphTiming *record=timing_for(&decision->key);
        if (dma_admission.faults) record->faults|=1u<<mode;
        else record->budget|=1u<<mode;
        fm1_irq_on();
    }

resume:
    guitar_route=previous_route;
    adaptive_services=previous_services;
    staged_graph=NULL;
    int resumed=store_resume_audio(previous);
    adaptive_busy=0;
    adaptive_notice(!resumed ? audio_stop_reason : dma_admission.result==PROBE_FAULT ?
        "DMA trial fault" : dma_admission.result==PROBE_OVER_BUDGET ? "DMA trial over budget" :
        "DMA trial failed");
    return FX_MODE;
}
