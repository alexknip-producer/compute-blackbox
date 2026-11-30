// SPDX-License-Identifier: GPL-3.0-only
// TIMER4 at the first observed ALNK handler entry and after the vendor handler
// finishes the pair. The peripheral does not timestamp the hardware boundary.
typedef struct {
    uint32_t peak, gap, last_end, last_service, split_start, fault_base;
#if COMPUTE_ADAPTIVE
    uint32_t gap_pressure;
#endif
    unsigned have_peak, have_gap, consecutive, split_valid;
} DmaMeter;
static DmaMeter dma_meter;

// Called once per successfully paired block, including across a split IRQ.
// Cap the observed free interval at the nominal time left for its own block:
// a delayed next interrupt must not create extra apparent headroom.
static void dma_meter_block(uint32_t start, uint32_t end, uint32_t period)
{
    DmaMeter *m = &dma_meter;
    uint32_t service = end - start;
#if COMPUTE_ADAPTIVE
    m->gap_pressure = 0;
#endif
    if (m->consecutive) {
        uint32_t gap = start - m->last_end;
        uint32_t limit = m->last_service < period ? period - m->last_service : 0;
        if (gap > limit) gap = limit;
#if COMPUTE_ADAPTIVE
        m->gap_pressure = period - gap;
#endif
        if (!m->have_gap || gap < m->gap) m->gap = gap;
        m->have_gap = 1;
    }
    if (service > m->peak) m->peak = service;
    m->last_service = service;
    m->last_end = end;
    m->have_peak = m->consecutive = 1;
}
