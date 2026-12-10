// SPDX-License-Identifier: GPL-3.0-only
// Included by the LLFX runtime. TIMER5 may query admission, but only the
// foreground can replace a graph, drain the serializer or open a DMA epoch.
typedef struct {
    uint32_t parameters;
    uint32_t image[FX_SLOTS]; // validated file CRC of each active slot
#if COMPUTE_M7
    uint16_t enabled, mhz, split, services;
#else
    unsigned enabled, split, services;
#endif
} GraphKey;

typedef struct {
    GraphKey key;
#if COMPUTE_WET
    uint8_t paired[MODE_COUNT];
#endif
    uint8_t clean[MODE_COUNT], used;
#if COMPUTE_M7
    uint32_t retry; // throttle repeat user requests after a failed measurement
    uint8_t retry_ram; // lack of scratch depends on resident, even bypassed, instances
    uint8_t qualified; // mask of sizes qualified on this exact graph
#endif
    unsigned demand[MODE_COUNT], window[MODE_COUNT], faults, budget;
} GraphTiming;

static GraphTiming timings[12]
#if COMPUTE_M7
    __attribute__((section(".fx_states")))
#endif
    ;
static GraphTiming *observing;
#if COMPUTE_WET
// Measured subset retained between opening the two duplex interfaces.
static GraphTiming *usb_baseline;
#endif
static unsigned next_timing, strikes, clean_blocks;
static uint32_t topology_edited_at;
static uint8_t topology_check_pending;
enum { TOPOLOGY_SETTLE_TICKS = 2000000u * FM1_TICKS_PER_US };
static const FxSetup *staged_graph;
static volatile unsigned adaptive_pending;
static uint8_t retry_services, retry_shift; // mask + 1, zero when no failed attempt
static uint32_t retry_since;
static const uint32_t SERVICE_RETRY_TICKS = 250000u * FM1_TICKS_PER_US;
static const char *adaptive_reason = "Minimum";
static volatile unsigned adaptive_revision, adaptive_warning;
static unsigned adaptive_headroom;
static int fixed_mode = -1, last_stream_mode = -1;
// Without a USB stream, trial small buffers against the complete running graph.
enum { MINIMAL_DSP_LIMIT = 90, SHORT_TRIAL_PERCENT = 120, SHORT_RUNNING_PERCENT = 98,
       SHORT_PROVEN_BLOCKS = 32 };
static int trial_size(int mode)
{
    return mode == DMA48_8 || mode == DMA48_16;
}

static unsigned dsp_limit = 80;
static const int latency_modes[] = {-1, DMA48_8, DMA48_16, DMA48_32, DMA48_64, DMA48_128};

static void adaptive_notice(const char *reason)
{
    if (adaptive_warning && adaptive_reason == reason) return;
    adaptive_reason = reason;
    adaptive_warning = 1;
    ++adaptive_revision;
}

static unsigned requested_services(void)
{
    unsigned load=m3_load();
#if COMPUTE_M7
    // The tuner is an input/output overlay at the current DMA size.
    load &= ~LOAD_TUNER;
#endif
    return (load & (LOAD_GATE | LOAD_TUNER | LOAD_REAMP)) | adaptive_usb_request;
}

static __attribute__((noinline,minsize)) GraphKey graph_key(const FxSetup *graph, unsigned services)
{
    GraphKey key = {.services = services};
#if COMPUTE_M7
    key.mhz=clock_domain;
#endif
    if (services & LOAD_REAMP) return key;
    for (unsigned i = 0; i < FX_SLOTS; ++i) {
        const FxInstance *inst = graph->slot[i];
        if (inst && (graph->enabled & (1u << i))) {
            key.enabled |= 1u << i;
            key.image[i] = inst->crc;
            key.parameters=(key.parameters^fx_budget_key(inst))*16777619u;
        }
    }
#if COMPUTE_WET
    for (uint32_t bits=sync_tail_plan(graph);bits;bits&=bits-1) {
        const FxInstance *tail=fx_instances+__builtin_ctz(bits);
        key.parameters=(key.parameters^tail->crc^fx_budget_key(tail))*16777619u;
    }
    FxInstance *tail=wet_retained(graph);
    if (tail && !wet_requested(graph))
        key.parameters=(key.parameters^tail->crc^fx_budget_key(tail))*16777619u;
#endif
    key.split = key.enabled && graph->parallel && graph->slot[0] && graph->slot[1];
    return key;
}

static __attribute__((noinline,minsize)) GraphTiming *find_timing(const GraphKey *key)
{
    for (unsigned i = 0; i < sizeof timings / sizeof timings[0]; ++i)
        if (timings[i].used && !memcmp(&timings[i].key, key, sizeof *key)) return timings+i;
    return 0;
}

// IRQs excluded. Keep recent graph evidence across bypass and topology edits.
static __attribute__((noinline,minsize)) GraphTiming *timing_for(const GraphKey *key)
{
    GraphTiming *record = find_timing(key);
    if (!record) {
        unsigned capacity = sizeof timings / sizeof timings[0];
        if (&timings[next_timing] == observing) next_timing = (next_timing + 1) % capacity;
        record = &timings[next_timing];
#if COMPUTE_WET
        if (record == usb_baseline) usb_baseline = 0;
#endif
        next_timing = (next_timing + 1) % capacity;
        memset(record,0,sizeof *record);
        record->key=*key;
        record->used=1;
    }
    return record;
}

typedef struct {
    GraphKey key;
    int mode;
    unsigned probe_modes, estimate;
    unsigned headroom, warning, hard_refusal;
    const char *reason;
} DmaDecision;

#if COMPUTE_WET
static unsigned usb_copy_cost(unsigned io, unsigned frames)
{
    unsigned us = ((io & LOAD_IN) ? 6 : 0) + ((io & LOAD_OUT) ? 4 : 0);
    return us * FM1_TICKS_PER_US * frames / EFFECT_FRAMES;
}

static int usb_observed_budget(const GraphTiming *sample, const GraphKey *target, int mode,
                               unsigned *peak, unsigned *window)
{
    if (!sample) return 0;
    unsigned changed = target->services ^ sample->key.services;
    if (changed & ~(LOAD_IN | LOAD_OUT)) return 0;
    unsigned added = changed & target->services;
    unsigned removed = changed & sample->key.services;
    // A running duplex peak also bounds the remaining simplex direction.
    if (removed && (added || sample != observing)) return 0;
    if (memcmp(target, &sample->key, __builtin_offsetof(GraphKey, services))) return 0;
    if ((sample->faults | sample->budget) & (1u << mode)) return removed ? 0 : -1;

    unsigned ticks = sample->demand[mode] + usb_copy_cost(added, modes[mode].frames);
    if (ticks > *peak) *peak = ticks;
    if (sample->window[mode] && sample->window[mode] < *window) *window = sample->window[mode];
    return sample->paired[mode] >= SHORT_PROVEN_BLOCKS;
}
#endif

static __attribute__((minsize)) DmaDecision plan_graph_for(const FxSetup *graph, unsigned services, int fixed, unsigned limit, unsigned minimum_frames, int transition)
{
    DmaDecision d = {.key = graph_key(graph, services), .reason = "Minimum"};
#if COMPUTE_M7
    FxInstance *nam=nam_requested(graph);
    if (nam) {
        unsigned count=0;
        int long_cab=0;
        for (unsigned i=0;i<FX_SLOTS;++i) {
            FxInstance *other=graph->slot[i];
            if (!(graph->enabled & (1u<<i))) continue;
            count+=nam_effect(other);
            if (split_effect(other) && fx_get(other,split_desc(other)[13])) long_cab=1;
        }
        const char *reason=0;
        if (!worker_online()) reason=worker_unavailable_reason();
        else if (nam_lane.owner==nam && nam_lane.failed) reason=nam_lane.failed;
        else if (count>1) reason="Second NAM active";
        else if (long_cab || spl.long_on || spl.running) reason="CPU1: Long CAB";
        else if (wet_requested(graph)) reason="CPU1: wet effect";
        else if (wet_retained(graph) || wet.inflight) reason="CPU1: wet tail";
        else if (services & (LOAD_IN|LOAD_OUT)) reason="CPU1: USB audio";
        if (reason) {
            d.mode=-1;
            d.hard_refusal=1;
            d.reason=reason;
            return d;
        }
    }
#endif
    // Engineering allowances in TIMER4 ticks. The M5 DMA16 empty peak was
    // 70 us. Reserve 20 us once per IRQ and 50 us per internal slice.
    unsigned service_ticks = 50 * FM1_TICKS_PER_US;
#if COMPUTE_WET
    uint32_t ringing=sync_tail_plan(graph);
    FxInstance *async = wet_requested(graph);
    unsigned wet_frames = async ? async->image[60] : wet_retained(graph) ? wet.frames : 0;
    if (wet_frames && (!async || (services & LOAD_REAMP))) service_ticks += 10 * FM1_TICKS_PER_US;
#endif
    if (d.key.split) service_ticks += 5 * FM1_TICKS_PER_US;
    if (services & LOAD_GATE) service_ticks += 20 * FM1_TICKS_PER_US;
    if (services & LOAD_TUNER) service_ticks += 15 * FM1_TICKS_PER_US;
#if !COMPUTE_WET
    if (services & LOAD_IN) service_ticks += 25 * FM1_TICKS_PER_US;
    if (services & LOAD_OUT) service_ticks += 60 * FM1_TICKS_PER_US;
#endif
    if (services & LOAD_REAMP) service_ticks += 8 * FM1_TICKS_PER_US;

    if (fixed < 0) limit = MINIMAL_DSP_LIMIT;
    // Include a prospective SET_INTERFACE in the lock before acknowledging it.
    int pinned = fixed;
    if (pinned < 0 && (services & (LOAD_IN | LOAD_OUT)))
        pinned = active_mode >= 0 ? active_mode : last_stream_mode;
    unsigned measured_slots=0;
    for (unsigned slot=0;slot<FX_SLOTS;++slot) {
        const FxInstance *inst=graph->slot[slot];
        if ((d.key.enabled&(1u<<slot)) && inst->budget_key==fx_budget_key(inst))
            measured_slots|=1u<<slot;
    }
#if COMPUTE_WET && COMPUTE_M7
    // A replacement on an established USB stream cannot trial another DMA.
    // Charge the entire proven old callback (including the removed effect)
    // plus the isolated costs of all new instances. This avoids charging
    // the same USB/service reservations again on top of a measured peak.
    unsigned added_slots=0;
    int bounded_edit=fixed<0 && pinned==active_mode && active_mode>=0 && observing &&
        graph!=&fx_live && !async && !wet.owner && !ringing && !nam && !spl.bound &&
        (services&(LOAD_IN|LOAD_OUT)) && services==observing->key.services &&
        !d.key.split && !observing->key.split && d.key.mhz==observing->key.mhz &&
        observing->paired[active_mode]>=SHORT_PROVEN_BLOCKS &&
        !((observing->faults|observing->budget)&(1u<<active_mode));
    if (bounded_edit) {
        GraphKey current=graph_key(&fx_live,services);
        bounded_edit=!memcmp(&current,&observing->key,sizeof current);
        for (unsigned i=0;i<FX_SLOTS && bounded_edit;++i) {
            if (!(d.key.enabled&(1u<<i))) continue;
            const FxInstance *inst=graph->slot[i];
            if (split_effect(inst) || fx_resources(inst->image)) bounded_edit=0;
            if (!(current.enabled&(1u<<i)) || inst!=fx_live.slot[i]) added_slots|=1u<<i;
        }
    }
#endif
    GraphTiming *record = find_timing(&d.key);
    Workload work = {0};
    int trial_mode = -1, larger_trial = -1;
    for (unsigned j = 1; j < sizeof latency_modes / sizeof latency_modes[0]; ++j) {
        int i = latency_modes[j];
        if (pinned >= 0 && i != pinned) continue;
        unsigned frames = modes[i].frames;
        if (frames<minimum_frames) continue;
#if COMPUTE_WET
        if (wet_frames && frames > wet_frames) continue;
#endif
        unsigned calls = frames <= EFFECT_FRAMES ? 1 : frames / EFFECT_FRAMES;
        unsigned demand = 20 * FM1_TICKS_PER_US + service_ticks * frames / EFFECT_FRAMES;
#if COMPUTE_WET
        if (!record || record->paired[i] < SHORT_PROVEN_BLOCKS)
            demand += usb_copy_cost(services, frames);
#endif
#if COMPUTE_WET && COMPUTE_M7
        unsigned replacement_cost=0;
#endif
        for (unsigned slot = 0; slot < FX_SLOTS; ++slot)
            if (d.key.enabled & (1u << slot)) {
                const FxInstance *inst = graph->slot[slot];
                unsigned live=(measured_slots&(1u<<slot)) ? fx_budget_cost(inst,frames) : 0;
                unsigned measured = frames > 16 ? inst->window_ticks[j-3] : 0;
                unsigned cost=live ? live : measured ? measured : calls * (frames == 8 ? inst->ticks8 : inst->ticks16);
#if COMPUTE_M7
                if (clock_domain==396) cost=(cost*10+10)/11;
#endif
                demand+=cost;
#if COMPUTE_WET && COMPUTE_M7
                if (added_slots&(1u<<slot)) replacement_cost+=cost+3*FM1_TICKS_PER_US*calls;
#endif
            }
#if COMPUTE_WET
        for (uint32_t bits=ringing;bits;bits&=bits-1) {
            const FxInstance *tail=fx_instances+__builtin_ctz(bits);
            demand+=calls*(frames==8 ? tail->ticks8 : tail->ticks16);
        }
#endif
        unsigned window = modes[i].period_ticks;
#if COMPUTE_WET
#if COMPUTE_M7
        if (bounded_edit && added_slots && observing->window[i]) {
            unsigned measured=observing->demand[i]+replacement_cost;
            if (measured<demand) demand=measured;
            if (observing->window[i]<window) window=observing->window[i];
        }
#endif
        if (fixed < 0 && graph == &fx_live && !adaptive_busy && i == active_mode &&
            (services & (LOAD_IN | LOAD_OUT))) {
            unsigned peak = 0;
            int live = usb_observed_budget(observing, &d.key, i, &peak, &window);
            int prior = usb_observed_budget(usb_baseline, &d.key, i, &peak, &window);
            if (live < 0 || prior < 0) continue;
            // Partial observations can increase the estimate. Only a warmed
            // route can supersede the pessimistic sum of isolated LLFX peaks.
            if (live || prior || peak > demand) demand = peak;
        }
#endif
        d.probe_modes |= 1u<<i;
        d.estimate=demand;
        if (record && fixed < 0 && ((record->faults | record->budget) & (1u << i))) continue;
#if COMPUTE_M7
        // Only a measurement at this exact DMA supersedes the isolated estimate.
        if (record && (record->qualified&(1u<<i) ||
            (record->paired[i]>=SHORT_PROVEN_BLOCKS && record->window[i])))
            demand=record->demand[i];
#endif
        // In size order. Separate cold probes can peak at different times.
        // Repeated pressure from the complete route vetoes a trial above.
        if (trial_mode < 0 && pinned < 0 && !(services & (LOAD_IN | LOAD_OUT)) && trial_size(i) &&
            ((record && record->clean[i] == SHORT_PROVEN_BLOCKS) ||
             demand <= window * SHORT_TRIAL_PERCENT / 100))
            trial_mode = i;
        if (record) {
            if (record->demand[i] > demand) demand = record->demand[i];
            if (record->window[i] && record->window[i] < window) window = record->window[i];
        }
        work.shortest_ticks[i] = window;
        work.worst_ticks[i] = demand;
        work.compatible |= 1u << i;
        if (transition==DMA_PRESSURE && larger_trial < 0)
            larger_trial = i;
    }
#if COMPUTE_M7
    if (nam && fixed>=0 && work.worst_ticks[fixed]>work.shortest_ticks[fixed]*98/100) {
        d.mode=-1;
        d.hard_refusal=1;
        d.reason="NAM DMA budget";
        return d;
    }
#endif
    if (fixed >= 0 && (work.compatible & (1u << fixed))) {
        d.mode = fixed;
        d.reason = "Fixed size";
        if (record && (record->faults & (1u << fixed))) {
            d.warning = 1;
            d.reason = "DMA faults";
        } else if (work.worst_ticks[fixed] > work.shortest_ticks[fixed] * limit / 100) {
            d.warning = 1;
            d.reason = "DSP LIMIT exceeded";
        }
    } else {
        d.mode = trial_mode >= 0 && transition!=DMA_RECHECK ? trial_mode : select_mode_limit(&work, limit);
        if (fixed >= 0) d.reason = "Wet block limit";
        else if (pinned >= 0) d.reason = d.mode < 0 ? "USB DMA: no budget" : "USB DMA locked";
        else if (d.mode < 0 && transition==DMA_PRESSURE && larger_trial >= 0) {
            // Repeated live pressure, but all larger sizes fail the estimate.
            // Try the next compatible size that has no veto from actual playback.
            d.mode = larger_trial;
            d.reason = "DMA load trial";
            d.warning = 1;
        } else if (d.mode < 0) d.reason = d.probe_modes ? "Estimated DSP budget" : "No compatible DMA";
        else if (d.mode != DMA48_8)
            d.reason = record && record->faults ? "Smaller DMA faults" : "Smaller DMA budget";
    }
    if (d.mode >= 0) {
        unsigned window = work.shortest_ticks[d.mode], demand = work.worst_ticks[d.mode];
        if (demand < window) d.headroom = 100 * (window - demand) / window;
    }
    return d;
}

static DmaDecision plan_graph(const FxSetup *graph, unsigned services, int fixed, unsigned limit)
{
    return plan_graph_for(graph, services, fixed, limit, 0, DMA_EDIT);
}

static int adaptive_admit(unsigned load)
{
    // SET_INTERFACE may enable both directions before the foreground runs.
    const FxSetup *graph = staged_graph ? staged_graph : &fx_live;
    if (adaptive_busy && (load & (LOAD_IN | LOAD_OUT) & ~adaptive_usb_request)) return 0;
#if COMPUTE_M7
    if (llp_work_parking && (load & (LOAD_IN | LOAD_OUT))) return 0;
#endif
    DmaDecision d = plan_graph(graph, (load & ~LOAD_EFFECTS) | adaptive_usb_request, fixed_mode, dsp_limit);
    if (d.mode < 0) adaptive_notice(d.reason);
    return d.mode >= 0;
}

static void adaptive_observe(unsigned ticks, int paired, int fault)
{
    if (!observing || adaptive_busy || (!paired && !fault)) return;
    if (budget_changed) {
        if (fault) budget_changed=2; // assign the fault to the new parameter epoch
        return;
    }
#if COMPUTE_M7
    // Exclude the tuner overlay from musical workload estimates. Actual
    // driver faults still go through the ordinary recovery path.
    if (tuning && !fault) return;
#endif
    unsigned bit = 1u << active_mode;
    unsigned window = dma_meter.block_window;
    if (!window || window > dma.mode->period_ticks) window = dma.mode->period_ticks;
    if (paired) {
#if COMPUTE_WET
        unsigned io = observing->key.services & (LOAD_IN|LOAD_OUT);
        if ((processed_load & io) == io && observing->paired[active_mode] < SHORT_PROVEN_BLOCKS)
            ++observing->paired[active_mode];
#endif
        if (ticks > observing->demand[active_mode]) observing->demand[active_mode] = ticks;
        unsigned *shortest = &observing->window[active_mode];
        if (!*shortest || window < *shortest) *shortest = window;
    }
    if (trial_size(active_mode) && observing->clean[active_mode] < SHORT_PROVEN_BLOCKS) {
        if (paired && !fault && dma_meter.previous_service &&
            ticks <= dma.mode->period_ticks * SHORT_RUNNING_PERCENT / 100 &&
            dma_meter.previous_service <= window * SHORT_RUNNING_PERCENT / 100) {
            if (++observing->clean[active_mode] == SHORT_PROVEN_BLOCKS && fixed_mode == active_mode) {
                observing->faults &= ~bit;
                observing->budget &= ~bit;
            }
        } else observing->clean[active_mode] = 0;
    }
    if ((observing->faults & bit) || (!fault && fixed_mode < 0 && (observing->budget & bit))) return;
    unsigned limit = fixed_mode < 0 ? MINIMAL_DSP_LIMIT : dsp_limit;
    unsigned timed = paired && dma_meter.previous_service > ticks ? dma_meter.previous_service : ticks;
    if (trial_size(active_mode) && fixed_mode < 0 && !(observing->key.services & (LOAD_IN | LOAD_OUT))) {
        limit = SHORT_RUNNING_PERCENT;
        // Match a callback to its own interval. An isolated peak gets one strike.
        timed = dma_meter.previous_service;
    }
    if (fault || timed > window * limit / 100) {
        clean_blocks = 0;
        if (++strikes >= 3) {
#if COMPUTE_M7
            if (nam_lane.owner && !nam_lane.failed && (fault || timed>=window)) {
                nam_fail(fault ? "NAM DMA fault" : "NAM IRQ deadline");
            }
#endif
            if (trial_size(active_mode) && (fault || fixed_mode < 0)) observing->clean[active_mode] = 0;
            if (fault) observing->faults |= bit;
            else if (fixed_mode < 0) observing->budget |= bit;
            if (strikes == 3 || fault) adaptive_pending = 1;
            strikes = 3;
        }
    } else if (strikes && ++clean_blocks >= 32) {
        strikes = clean_blocks = 0;
    }
}

static void adaptive_status(const DmaDecision *d)
{
    adaptive_reason = d->reason;
    adaptive_headroom = d->headroom;
    adaptive_warning = d->warning;
    ++adaptive_revision;
}


#if COMPUTE_M7
enum { PROBE_IDLE, PROBE_NO_SCRATCH, PROBE_RESOURCES, PROBE_START,
       PROBE_FAULT, PROBE_TIMEOUT, PROBE_OVER_BUDGET, PROBE_ACCEPTED };
static volatile struct {
    unsigned attempts, frames, peak, interval, faults, blocks, result, estimate, selected;
} dma_admission;
static unsigned probe_route(const FxSetup *next, const EffectRoute *route, DmaDecision *decision);
#endif

// Route storage and all referenced instances are prepared before publication.

static __attribute__((minsize)) unsigned commit_latency(const FxSetup *next, const EffectRoute *route, int fixed, unsigned limit, int transition)
{

    unsigned services = requested_services();
    int hold_dma = transition == DMA_HOLD;
    if (hold_dma && active_mode < 0) {
        fm1_irq_on();
        adaptive_notice("Audio stopped");
        return FX_MODE;
    }
    int pressure = transition == DMA_PRESSURE;
    unsigned floor = 0;
    if (fixed<0 && active_mode>=0 && transition!=DMA_EDIT && transition!=DMA_RECHECK)
        floor=modes[active_mode].frames+pressure;
    DmaDecision d;
    int keep_current=fixed<0;
#if COMPUTE_M7
    // A replacement's intermediate graph only releases work. In FIXED the
    // final candidate is still admitted normally at the preset's DMA size.
    if (hold_dma && next->retire && fixed==active_mode) keep_current=1;
#endif
    if (keep_current && active_mode>=0 && services==adaptive_services && (transition==DMA_HOLD || transition==DMA_TOGGLE) &&
        !(next->enabled & ~fx_live.enabled)) {
        // Only bypass bits were cleared. Publish spillover and change the
        // timing identity without running admission or touching the driver.
        d=(DmaDecision){.key=graph_key(next,services), .mode=active_mode, .reason="Scene / DMA held"};
    } else {
        d=plan_graph_for(next,services,hold_dma && fixed>=0 ? active_mode : fixed,
                         limit,floor,transition);
    }
    if (hold_dma && fixed>=0 && d.mode>=0 && !d.warning) d.reason="Scene / DMA held";
    // Foreground owns topology and parameters. Planning may be preempted by
    // audio; only route publication needs global exclusion.
    fm1_irq_off();
    if (services!=requested_services()) goto services_changed;
    if (transition==DMA_RECHECK) {
        int smaller=d.mode>=0 && modes[d.mode].frames<modes[active_mode].frames;
        if (adaptive_pending || strikes || !smaller) goto unchanged;
    }
#if COMPUTE_WET
    // EP0 has already admitted and enabled these interfaces on this DMA.
    // A peak between ACK and foreground publication is running-stream
    // pressure. Leaving the old service mask here would silently drop PCM.
    unsigned io = services & (LOAD_IN | LOAD_OUT);
    if (transition == DMA_SERVICES && d.mode < 0 && !d.hard_refusal && active_mode >= 0 && io &&
        services != adaptive_services && !((services ^ adaptive_services) & ~(LOAD_IN | LOAD_OUT)) &&
        (m3_load() & io) == io) {
        d.mode = active_mode;
        d.warning = 1;
        d.reason = "Peak exceeds limit";
    }
#endif
    int probed=0;
#if COMPUTE_M7
    if (d.mode<0 && transition<=DMA_TOPOLOGY && fixed<0 && !d.hard_refusal &&
        d.probe_modes && !tuning && !(services&(LOAD_IN|LOAD_OUT|LOAD_REAMP))) {
        unsigned rc=probe_route(next,route,&d);
        if (rc) return rc;
        probed=1; // probe_route returns with IRQs excluded on success
    }
#endif
    if (d.mode < 0) {
        fm1_irq_on();
        adaptive_notice(d.reason);
        return FX_MODE;
    }
    const char *failure = "DMA switch failed";
    int previous = active_mode;
    int restart = probed || previous != d.mode;
#if COMPUTE_M7
    if (!restart && next!=&fx_live) {
        sync_prepare(next);
        if (services!=requested_services()) goto services_changed;
    }
#endif
    EffectRoute old_route = guitar_route;
    unsigned old_services = adaptive_services;
    if (restart && !probed) {
        store_audio_restarted = 0;
        staged_graph = next;
        adaptive_busy = 1;
        fm1_irq_on();
        if (previous >= 0 && !drain_and_stop()) goto rollback;
        fm1_irq_off();
#if COMPUTE_M7
        sync_prepare(next);
#endif
    }

    guitar_route = *route;
    adaptive_services = services;
    if (restart && !probed) {
        // The first muted blocks also exercise the new DSP. If the driver
        // detects an ownership/deadline fault, exclude that size for this
        // graph and try the next eligible size. Other open failures roll back.
        while (d.mode >= 0) {
            AudioStats *s = &stats[d.mode];
            unsigned before = s->faults, bad = s->bad_address, active = s->active_reject, reclaimed = s->reclaimed;
            fm1_irq_on();
            int started = start_audio(d.mode);
            // One timing-only failure during muted MINIMAL startup gets one
            // fresh epoch. Both banks must pass the complete startup check.
            if (!started && fixed < 0 && trial_size(d.mode) && !(services & (LOAD_IN | LOAD_OUT)) &&
                s->faults != before && s->bad_address == bad && s->active_reject == active && s->reclaimed == reclaimed) {
                before = s->faults;
                started = start_audio(d.mode);
            }
            if (started) {
                // The amp is still muted. Charge the actual startup peak and
                // shortest observed pair interval before accepting this epoch.
                fm1_irq_off();
                GraphTiming *record = timing_for(&d.key);
                unsigned window = dma_meter.shortest_window;
                if (dma_meter.peak > record->demand[d.mode])
                    record->demand[d.mode] = dma_meter.peak;
                if (window && (!record->window[d.mode] || window < record->window[d.mode]))
                    record->window[d.mode] = window;
                d = plan_graph_for(next, services, fixed, limit, floor, transition);
                if (transition == DMA_PRESSURE && d.mode < 0 && !d.hard_refusal) {
                    // Both banks passed startup. Resume this measured trial
                    // and let actual callbacks decide whether to step again.
                    d.mode = active_mode;
                    d.warning = 1;
                    d.reason = "DMA load trial";
                }
                if (d.mode == active_mode) break;
                fm1_irq_on();
                stop_audio();
                if (transition==DMA_RECHECK) goto rollback;
            } else {
                if (stats[d.mode].faults == before || transition==DMA_RECHECK) {
                    failure = audio_stop_reason;
                    goto rollback;
                }
                fm1_irq_off();
                GraphTiming *record = timing_for(&d.key);
                record->clean[d.mode] = 0;
                record->faults |= 1u << d.mode;
                if (fixed >= 0) {
                    failure = "DMA faults";
                    fm1_irq_on();
                    goto rollback;
                }
                d = plan_graph_for(next, services, fixed, limit, floor, transition);
                fm1_irq_on();
            }
            fm1_irq_off();
        }
        if (d.mode < 0) {
            failure = d.reason;
            fm1_irq_on();
            goto rollback;
        }
    }

    GraphTiming *record = timing_for(&d.key);
#if COMPUTE_WET
    if (restart || next != &fx_live || ((old_services ^ services) & ~(LOAD_IN | LOAD_OUT))) {
        usb_baseline = 0;
        record->paired[d.mode] = 0;
    } else if (record != observing) {
        if (observing && observing->paired[d.mode] == SHORT_PROVEN_BLOCKS)
            usb_baseline = observing;
        if (usb_baseline == record) usb_baseline = 0;
        record->paired[d.mode] = 0;
    }
#endif
    if (record != observing)
        dma_meter = (DmaMeter){.fault_base = dma.stats->faults};
    observing = record;
    budget_changed=0;
#if COMPUTE_WET
    sync_tail_commit(next);
    wet_commit(next);
#if COMPUTE_M7
    if (nam_lane.owner!=nam_requested(next)) nam_detach();
#endif
#if COMPUTE_M7
    split_commit(next,restart || ((services^old_services)&LOAD_REAMP));
#endif
#endif
#if COMPUTE_M7
    if (restart) scene_arm=scene_left=0;
    else if (!(services & LOAD_REAMP) && next->enabled!=fx_live.enabled) scene_arm=1;
#endif
#if COMPUTE_M7
    fx_graph_tempo(next);
    midi_graph_commit(next,restart || ((services^old_services)&LOAD_REAMP));
    for (unsigned i=0;i<FX_SLOTS;++i)
        if (next->slot[i] && !(next->enabled & (1u<<i))) next->slot[i]->value[LLFX_FOOT_HELD]=0;
#endif
    // A routing-only publication can use topology admission, but only changed
    // slot contents/order earn a later downshift.
    if (transition==DMA_TOPOLOGY && fixed<0 && memcmp(fx_live.slot,next->slot,sizeof fx_live.slot)) {
        topology_edited_at=fm1_ticks();
        topology_check_pending=1;
    } else if (fixed>=0 || transition==DMA_EDIT || pressure) topology_check_pending=0;
    fx_live = *next;
#if COMPUTE_WET
    fx_live.retire=0;
#endif
    fixed_mode = fixed;
    dsp_limit = limit;
    last_stream_mode = d.mode;
    strikes = clean_blocks = adaptive_pending = 0;
    retry_services = 0;
    if (restart) {
        resume_mode = -1;
        store_audio_restarted = 1;
    }
    staged_graph = 0;
    adaptive_busy = 0;
    adaptive_status(&d);
unchanged:
    fm1_irq_on();
    return FX_OK;

services_changed:
    fm1_irq_on();
    adaptive_notice("USB routing changed");
    return FX_MODE;

rollback:
    // The driver is stopped and masked here. Restore the old graph before
    // its first callback. A failed rollback leaves the amp muted.
#if COMPUTE_M7
    if (nam_lane.owner!=nam_requested(&fx_live)) nam_detach();
#endif
    guitar_route = old_route;
    adaptive_services = old_services;
    staged_graph = 0;
    if (previous >= 0 && !store_resume_audio(previous)) failure = audio_stop_reason;
    adaptive_busy = 0;
    adaptive_notice(failure);
    return FX_MODE;
}

// The candidate setting becomes visible to USB and ALNK only on success.
static unsigned set_latency(int mode, unsigned limit)
{
    if ((mode != -1 && (mode < DMA48_64 || mode >= MODE_COUNT)) || limit < 50 || limit > 90)
        return FX_MODE;
    return commit_latency(&fx_live, &guitar_route, mode, limit, DMA_EDIT);
}

static __attribute__((noinline,minsize)) void adaptive_service(void)
{
    if (resume_mode >= 0 && active_mode < 0) return;
#if COMPUTE_M7
    if (nam_lane.failed && nam_lane.owner) {
        FxSetup safe=fx_live;
        for (unsigned i=0;i<FX_SLOTS;++i)
            if (safe.slot[i]==nam_lane.owner) safe.enabled &= ~(1u<<i);
        const char *reason=nam_lane.failed;
        if (!fx_publish_route(&safe,DMA_TOGGLE)) adaptive_notice(reason);
        return;
    }
#endif
    unsigned services = requested_services();
    if (budget_changed && !adaptive_busy) {
        GraphKey current=graph_key(&fx_live,adaptive_services);
        fm1_irq_off();
        observing=timing_for(&current);
        // A knob edit changes the cache key, not the physical DMA epoch.
        // Count a fault on the first edited block under the normal strike rule.
        unsigned fault=budget_changed&2;
        budget_changed=0;
        if (fault && active_mode>=0) adaptive_observe(0,0,1);
        fm1_irq_on();
    }
    if (topology_check_pending && fm1_ticks()-topology_edited_at>=TOPOLOGY_SETTLE_TICKS) {
        topology_check_pending=0;
        if (!adaptive_pending && services==adaptive_services && fixed_mode<0 && active_mode>=0 &&
            !(COMPUTE_M7 && tuning) && !(services&(LOAD_IN|LOAD_OUT)))
            commit_latency(&fx_live,&guitar_route,fixed_mode,dsp_limit,DMA_RECHECK);
    }
    if (!adaptive_pending && services == adaptive_services) {
        retry_services=0;
        return;
    }
    if (retry_services == services + 1 && fm1_ticks() - retry_since < (SERVICE_RETRY_TICKS << retry_shift)) return;
    fm1_irq_off();
    int pressure = adaptive_pending;
    adaptive_pending = 0;
    fm1_irq_on();
    if (pressure && (fixed_mode >= 0 || (services & (LOAD_IN | LOAD_OUT))) &&
        services == adaptive_services) {
        adaptive_notice(active_mode >= 0 && observing && (observing->faults & (1u << active_mode)) ?
                        "DMA faults" : "Peak exceeds limit");
        return;
    }
    // A rejected estimate leaves the active graph and DMA epoch usable.
    // Keep rendering and reporting pressure. The transfer watchdog still
    // handles a stalled driver and callbacks still validate bank ownership.
    int pressure_only = pressure && services == adaptive_services;
    if (commit_latency(&fx_live, &guitar_route, fixed_mode, dsp_limit,
                       pressure_only ? DMA_PRESSURE : DMA_SERVICES)) {
        if (retry_services != services + 1) retry_shift = 0;
        else if (retry_shift < 5) ++retry_shift;
        retry_services = services + 1;
        retry_since = fm1_ticks();
        if (pressure_only) adaptive_pending = 1;
    }
}
