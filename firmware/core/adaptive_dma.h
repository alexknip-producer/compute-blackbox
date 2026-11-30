// SPDX-License-Identifier: GPL-3.0-only
// Included by the LLFX runtime. TIMER5 may query admission, but only the
// foreground can replace a graph, drain the serializer or open a DMA epoch.
typedef struct {
    uint32_t image[FX_SLOTS]; // validated file CRC of each active slot
    unsigned enabled, split, services;
} GraphKey;

typedef struct {
    GraphKey key;
    unsigned used, demand[3], faults, budget; // masks use AudioMode IDs
} GraphTiming;

static GraphTiming timings[12], *observing;
static unsigned next_timing, strikes, clean_blocks;
static const FxSetup *staged_graph;
static volatile unsigned adaptive_pending;
static unsigned serviced_request;
static const char *adaptive_reason = "Minimum";
static unsigned adaptive_headroom, adaptive_revision;

static unsigned requested_services(void)
{
    return (m3_load() & (LOAD_GATE | LOAD_TUNER | LOAD_REAMP)) | adaptive_usb_request;
}

static GraphKey graph_key(const FxSetup *graph, unsigned services)
{
    GraphKey key = {.services = services};
    if (services & LOAD_REAMP) return key;
    for (unsigned i = 0; i < FX_SLOTS; ++i) {
        const FxInstance *inst = graph->slot[i];
        if (inst && (graph->enabled & (1u << i))) {
            key.enabled |= 1u << i;
            key.image[i] = inst->crc;
        }
    }
    key.split = key.enabled && graph->parallel && graph->slot[0] && graph->slot[1];
    return key;
}

static GraphTiming *find_timing(const GraphKey *key)
{
    for (unsigned i = 0; i < sizeof timings / sizeof timings[0]; ++i)
        if (timings[i].used && !memcmp(&timings[i].key, key, sizeof *key)) return timings+i;
    return 0;
}

// IRQs excluded. Keep recent graph evidence across bypass and topology edits.
static GraphTiming *timing_for(const GraphKey *key)
{
    GraphTiming *record = find_timing(key);
    if (!record) {
        unsigned capacity = sizeof timings / sizeof timings[0];
        if (&timings[next_timing] == observing) next_timing = (next_timing + 1) % capacity;
        record = &timings[next_timing];
        next_timing = (next_timing + 1) % capacity;
        *record = (GraphTiming){.key = *key, .used = 1};
    }
    return record;
}

typedef struct {
    GraphKey key;
    int mode;
    unsigned headroom;
    const char *reason;
} DmaDecision;

static DmaDecision plan_graph(const FxSetup *graph, unsigned services)
{
    DmaDecision d = {.key = graph_key(graph, services), .reason = "Minimum"};
    GraphTiming *record = find_timing(&d.key);
    // Engineering allowances in TIMER4 ticks. The M5 DMA16 empty peak was
    // 70 us. Reserve 20 us once per IRQ and 50 us per internal slice.
    unsigned slice = 50 * FM1_TICKS_PER_US;
    for (unsigned i = 0; i < FX_SLOTS; ++i)
        if (d.key.enabled & (1u << i)) slice += graph->slot[i]->slice_ticks;
    if (d.key.split) slice += 5 * FM1_TICKS_PER_US;
    if (services & LOAD_GATE) slice += 20 * FM1_TICKS_PER_US;
    if (services & LOAD_TUNER) slice += 15 * FM1_TICKS_PER_US;
    if (services & LOAD_IN) slice += 25 * FM1_TICKS_PER_US;
    if (services & LOAD_OUT) slice += 60 * FM1_TICKS_PER_US;
    if (services & LOAD_REAMP) slice += 8 * FM1_TICKS_PER_US;

    Workload work = {0};
    for (int i = 0; i < MODE_COUNT; ++i) {
        if (modes[i].rate != 48000) continue;
        unsigned frames = modes[i].frames, bit = 1u << i;
        unsigned demand = 20 * FM1_TICKS_PER_US + slice * (frames / EFFECT_FRAMES);
        unsigned window = modes[i].period_ticks;
        if (record && record->demand[i-DMA48_64] > demand) demand = record->demand[i-DMA48_64];
        work.shortest_ticks[i] = window;
        work.worst_ticks[i] = demand;
        if (!record || !((record->faults | record->budget) & bit)) work.compatible |= bit;
    }
    d.mode = select_mode(&work);
    unsigned faults = record ? record->faults : 0;
    int fault16 = faults & (1u << DMA48_16);
    if (d.mode == DMA48_32) d.reason = fault16 ? "16: DMA faults" : "16: over budget";
    if (d.mode == DMA48_64) {
        if (faults & (1u << DMA48_32))
            d.reason = fault16 ? "16/32: DMA faults" : "16 budget, 32 faults";
        else d.reason = fault16 ? "16 faults, 32 budget" : "16/32: over budget";
    }
    if (d.mode < 0) d.reason = fault16 ? "16 faults, no DMA fits" : "Budget: no DMA fits";
    else
        d.headroom = 100 * (work.shortest_ticks[d.mode] - work.worst_ticks[d.mode]) /
                     work.shortest_ticks[d.mode];
    return d;
}

static int adaptive_admit(unsigned load)
{
    // SET_INTERFACE may enable both directions before the foreground runs.
    const FxSetup *graph = staged_graph ? staged_graph : &fx_live;
    return plan_graph(graph, (load & ~LOAD_EFFECTS) | adaptive_usb_request).mode >= 0;
}

static void adaptive_observe(unsigned ticks, int paired, int fault)
{
    if (!observing || adaptive_busy || (!paired && !fault)) return;
    unsigned bit = 1u << active_mode;
    if ((observing->faults | observing->budget) & bit) return;
    if (paired && ticks > observing->demand[active_mode-DMA48_64])
        observing->demand[active_mode-DMA48_64] = ticks;
    if (fault || ticks > dma.mode->period_ticks * 7 / 10) {
        clean_blocks = 0;
        if (++strikes >= 3) {
            if (fault) observing->faults |= bit;
            else observing->budget |= bit;
            adaptive_pending = 1;
        }
    } else if (strikes && ++clean_blocks >= 32) {
        strikes = clean_blocks = 0;
    }
}

static void adaptive_status(const char *reason, unsigned headroom)
{
    adaptive_reason = reason;
    adaptive_headroom = headroom;
    ++adaptive_revision;
}

// Atomic publication even for a future whole-preset replacement. Route storage
// and all referenced instances are prepared by the caller before entering.
static unsigned adaptive_commit(const FxSetup *next, const EffectRoute *route)
{
    fm1_irq_off();
    unsigned services = requested_services();
    DmaDecision d = plan_graph(next, services);
    if (d.mode < 0) {
        fm1_irq_on();
        adaptive_status(d.reason, adaptive_headroom);
        return FX_MODE;
    }
    int previous = active_mode;
    int restart = previous != d.mode;
    EffectRoute old_route = guitar_route;
    unsigned old_services = adaptive_services;
    if (restart) {
        staged_graph = next;
        adaptive_busy = 1;
        store_audio_restarted = 1; // foreground health check and Master fade-in
        fm1_irq_on();
        if (!drain_and_stop()) goto rollback;
        fm1_irq_off();
    }

    guitar_route = *route;
    adaptive_services = services;
    if (restart) {
        // The first muted blocks also exercise the new DSP. If the driver
        // detects an ownership/deadline fault, exclude that size for this
        // graph and try the next eligible size. Other open failures roll back.
        while (d.mode >= 0) {
            unsigned before = stats[d.mode].faults;
            fm1_irq_on();
            if (start_audio(d.mode)) {
                fm1_irq_off();
                break;
            }
            if (stats[d.mode].faults == before) goto rollback;
            fm1_irq_off();
            timing_for(&d.key)->faults |= 1u << d.mode;
            d = plan_graph(next, services);
        }
        if (d.mode < 0) {
            fm1_irq_on();
            goto rollback;
        }
    }

    GraphTiming *record = timing_for(&d.key);
    if (record != observing)
        dma_meter = (DmaMeter){.fault_base = dma.stats->faults};
    observing = record;
    fx_live = *next;
    strikes = clean_blocks = adaptive_pending = 0;
    serviced_request = services;
    staged_graph = 0;
    adaptive_busy = 0;
    adaptive_status(d.reason, d.headroom);
    fm1_irq_on();
    return FX_OK;

rollback:
    // The driver is stopped and masked here. Restore the old graph before
    // its first callback. A failed rollback leaves the amp muted.
    guitar_route = old_route;
    adaptive_services = old_services;
    staged_graph = 0;
    if (previous >= 0) start_audio(previous);
    adaptive_busy = 0;
    adaptive_status("DMA switch failed", adaptive_headroom);
    return FX_MODE;
}

static void adaptive_service(void)
{
    unsigned services = requested_services();
    if (!adaptive_pending && services == serviced_request) return;
    fm1_irq_off();
    int pressure = adaptive_pending;
    adaptive_pending = 0;
    fm1_irq_on();
    serviced_request = services;
    if (adaptive_commit(&fx_live, &guitar_route) && pressure) {
        // No viable larger mode or the larger driver failed to start. Quiesce
        // once. A later graph/service edit can start a fresh eligible epoch.
        adaptive_busy = 1;
        drain_and_stop();
        adaptive_busy = 0;
        audio_stop_reason = "DMA deadline";
        observing = 0;
    }
}
