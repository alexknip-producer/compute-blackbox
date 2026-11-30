// SPDX-License-Identifier: GPL-3.0-only
// CPU0 foreground owns all descriptors. The IRQ sees only the published route.
#include "llfx.h"

#ifndef COMPUTE_M6
#define COMPUTE_M6 0
#endif

enum { FX_SLOTS = 2, FX_BANKS = FX_SLOTS + 1, FX_CAPACITY = COMPUTE_M6 ? 65534 : 4096,
       FX_PARAMS = 8, FX_STATE = COMPUTE_ADAPTIVE ? 4800 : 512, FX_HEADER = 64, FX_PARAM_SIZE = 16 };
enum { FX_OK, FX_FORMAT, FX_ABI, FX_BOUNDS, FX_CRC, FX_ORDER, FX_MODE };
typedef struct {
    const uint8_t *image;
    LlfxProcess *process;
#if COMPUTE_ADAPTIVE
    uint32_t crc, ticks8, ticks16;
#endif
    uint8_t value[FX_PARAMS];
    uint32_t state[FX_STATE / 4] __attribute__((aligned(16)));
} FxInstance;
typedef struct {
    FxInstance *slot[FX_SLOTS];
    unsigned enabled, parallel;
} FxSetup;
static FxSetup fx_live;
#if COMPUTE_ADAPTIVE
static FxInstance fx_instances[FX_BANKS] __attribute__((section(".fx_states")));
#else
static FxInstance fx_instances[FX_BANKS];
#endif
static uint8_t fx_transfer[FX_CAPACITY];
#if COMPUTE_M6
extern uint8_t _llfx_banks[];
#ifndef FX_POOL_BYTES
extern char _llfx_end[];
#define FX_POOL_BYTES ((uintptr_t)_llfx_end - (uintptr_t)_llfx_banks)
#endif
#else
extern uint8_t _llfx_banks[FX_BANKS][FX_CAPACITY];
#endif
static unsigned fx_route_bank;
typedef union {
    EffectInstance alignment;
    uint8_t bytes[FX_SLOTS*sizeof(EffectInstance) + EFFECT_FRAMES*2*sizeof(int32_t)];
} FxRouteStorage;
static FxRouteStorage fx_routes[2];

static unsigned fx_u16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }
static uint32_t fx_u32(const uint8_t *p) { return fx_u16(p) | (uint32_t)fx_u16(p+2) << 16; }
static const uint8_t *fx_param(const uint8_t *image, unsigned index)
{
    return image + FX_HEADER + index * FX_PARAM_SIZE;
}

static int fx_label(const uint8_t *p, unsigned n)
{
    if (!*p) return 0;
    for (unsigned i = 0; i < n; ++i) {
        if (!p[i]) return 1;
        if (p[i] < 32 || p[i] > 126) return 0;
    }
    return 0;
}

static unsigned fx_validate(const uint8_t *p, unsigned n)
{
    if (n < FX_HEADER + 4 || n > FX_CAPACITY || memcmp(p, "LLFX", 4) ||
        fx_u32(p+8) != n) return FX_FORMAT;
    uint32_t crc = ~0u;
    for (unsigned i = 0; i < n-4; ++i) {
        crc ^= p[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((0u - (crc & 1)) & 0xedb88320u);
    }
    if (~crc != fx_u32(p+n-4)) return FX_CRC;
    if (p[4] != 1 || p[5] != 1 ||
#if COMPUTE_ADAPTIVE
        p[6] != 1 || // ABI 1.1 processes both 8- and 16-frame calls immediately.
#else
        p[6] > 1 ||
#endif
        p[7] != 1 || fx_u32(p+20) != 48000 ||
        fx_u16(p+24) != EFFECT_FRAMES || p[33] != 1 || p[34] != 1 || p[35] ||
        fx_u16(p+38) || fx_u32(p+60)) return FX_ABI;
    unsigned code = fx_u16(p+28), entry = fx_u16(p+30);
    if (p[32] > FX_PARAMS || fx_u16(p+26) > FX_STATE || (entry & 1) || (code & 1) ||
        entry >= code || FX_HEADER + p[32]*FX_PARAM_SIZE + code + 4 != n) return FX_BOUNDS;
    if (!fx_u32(p+12) || !fx_u32(p+16) || !fx_label(p+40, 20)) return FX_FORMAT;
    for (unsigned i = 0; i < p[32]; ++i) {
        const uint8_t *v = fx_param(p, i);
        if (!fx_label(v, 12) || v[12] > v[14] || v[14] > v[13] || !v[15] ||
            (v[13]-v[12]) % v[15] || (v[14]-v[12]) % v[15]) return FX_FORMAT;
    }
    return FX_OK;
}

static void fx_process(void *opaque, int32_t *stereo, unsigned frames)
{
    FxInstance *inst = opaque;
    inst->process(inst->state, inst->value, stereo, frames);
}

#if COMPUTE_ADAPTIVE
#include "adaptive_dma.h"
#endif

static unsigned fx_publish(const FxSetup *next)
{
    EffectSlot slots[FX_SLOTS];
    for (unsigned i = 0; i < FX_SLOTS; ++i) {
        slots[i].instance = (EffectInstance){fx_process, next->slot[i]};
        slots[i].enabled = next->slot[i] && (next->enabled & (1u << i));
    }
    int split = next->parallel && next->slot[0] && next->slot[1];
    EffectBranch branches[2] = {{slots, split ? 1 : 2, split ? EFFECT_UNITY/2 : EFFECT_UNITY},
                                {slots + 1, 1, split ? EFFECT_UNITY/2 : 0}};
    EffectRoute route;
    FxRouteStorage *storage = &fx_routes[fx_route_bank ^ 1];
    if (!effect_route_prepare(&route, branches, storage, sizeof *storage)) return FX_BOUNDS;
#if COMPUTE_ADAPTIVE
    unsigned status = adaptive_commit(next, &route);
    if (status) return status;
    fx_route_bank ^= 1;
#else
    fm1_irq_off();
    if (route.count && (next->enabled & ~fx_live.enabled ||
#if COMPUTE_M6
                        // Dropping a slot during removal only reduces the workload.
                        (next->slot[0] && next->slot[0] != fx_live.slot[0]) ||
                        (next->slot[1] && next->slot[1] != fx_live.slot[1])
#else
                        next->slot[0] != fx_live.slot[0] || next->slot[1] != fx_live.slot[1]
#endif
                        ) && !m3_admit(m3_load() | LOAD_EFFECTS)) {
        fm1_irq_on();
        return FX_MODE;
    }
    guitar_route = route;
    fx_live = *next;
    fx_route_bank ^= 1;
    fm1_irq_on();
#endif
    return FX_OK;
}

// Deduplicate immutable images. The extra code bank and instance are never
// referenced by the old route while a replacement is being prepared.
static unsigned fx_install(const uint8_t *file, unsigned len, unsigned slot, unsigned parallel)
{
    if (slot >= FX_SLOTS || parallel > 1) return FX_BOUNDS;
    unsigned status = fx_validate(file, len);
    if (status) {
#if COMPUTE_ADAPTIVE
        if (status == FX_ABI) adaptive_notice("LLFX incompatible");
#endif
        return status;
    }
#if COMPUTE_ADAPTIVE
    FxInstance *current = fx_live.slot[slot];
    if (current && fx_u32(current->image+8) == len && !memcmp(current->image, file, len)) {
        FxSetup next = fx_live;
        next.enabled |= 1u << slot;
        next.parallel = parallel;
        return fx_publish(&next);
    }
#endif
    const uint8_t *image = 0;
    uint8_t *free_bank = 0;
    FxInstance *fresh = 0;
#if COMPUTE_M6
    for (unsigned i = 0; i < FX_BANKS; ++i)
        if (fx_live.slot[0] != &fx_instances[i] && fx_live.slot[1] != &fx_instances[i])
            fresh = &fx_instances[i];
    for (unsigned s = 0; s < FX_SLOTS; ++s) {
        const FxInstance *live = fx_live.slot[s];
        if (live && fx_u32(live->image+8) == len && !memcmp(live->image, file, len))
            image = live->image;
    }
    // First fit in executable SRAM. Both old images remain live through admission.
    for (unsigned offset = 0; !image && offset + len <= FX_POOL_BYTES;) {
        unsigned advance = offset;
        for (unsigned s = 0; s < FX_SLOTS; ++s) {
            const FxInstance *live = fx_live.slot[s];
            if (!live) continue;
            unsigned start = live->image - _llfx_banks;
            unsigned end = start + fx_u32(live->image+8);
            if (offset < end && start < offset + len && end > advance) advance = end;
        }
        if (advance == offset) { free_bank = _llfx_banks + offset; break; }
        offset = (advance + 15u) & ~15u;
    }
    if (!image && !free_bank) return FX_BOUNDS;
#else
    for (unsigned i = 0; i < FX_BANKS; ++i) {
        uint8_t *bank = _llfx_banks[i];
        int used = 0, occupied = 0;
        for (unsigned s = 0; s < FX_SLOTS; ++s) {
            FxInstance *live = fx_live.slot[s];
            used |= live && live->image == bank;
            occupied |= live == &fx_instances[i];
        }
        if (!occupied) fresh = &fx_instances[i];
        if (!used) free_bank = bank;
        else if (fx_u32(bank+8) == len && !memcmp(bank, file, len)) image = bank;
    }
#endif
    if (!image) {
        memcpy(free_bank, file, len);
        FX_CODE_SYNC();
        image = free_bank;
    }
    memset(fresh, 0, sizeof *fresh);
    fresh->image = image;
    fresh->process = FX_BIND(fx_param(image, image[32]), fx_u16(image+28), fx_u16(image+30));
    for (unsigned i = 0; i < image[32]; ++i) fresh->value[i] = fx_param(image, i)[14];
    // A revision that appends controls keeps compatible positional values.
    // New controls retain their declared defaults (KENTAUR MIX starts at 100).
    FxInstance *old = fx_live.slot[slot];
    if (old && fx_u32(old->image+12) == fx_u32(image+12) &&
        fx_u32(old->image+16) < fx_u32(image+16) && old->image[32] < image[32]) {
        for (unsigned i = 0; i < old->image[32]; ++i) {
            const uint8_t *param = fx_param(image,i);
            unsigned v = old->value[i];
            if (v >= param[12] && v <= param[13] && (v-param[12]) % param[15] == 0)
                fresh->value[i] = v;
        }
    }
#if COMPUTE_ADAPTIVE
    // Time the actual entry at each call size, first with cold state and
    // again while all controls slew. The published instance stays pristine.
    fresh->crc = fx_u32(image + len - 4);
    unsigned known = fx_u32(image+12) == 0x4b4c4f4e && fx_u32(image+16) == 4;
    for (unsigned frames = 8; frames <= EFFECT_FRAMES; frames *= 2) {
        // This prepared instance is unpublished until admission succeeds.
        memset(fresh->state, 0, fx_u16(image+26));
        uint8_t params[FX_PARAMS];
        memcpy(params, fresh->value, sizeof params);
        unsigned peak = (known ? 40u : 60u) * FM1_TICKS_PER_US * frames / 16;
        for (unsigned pass = 0; pass < 3; ++pass) {
            int32_t signal[EFFECT_FRAMES * SLOTS];
            for (unsigned i = 0; i < frames*SLOTS; ++i)
                signal[i] = ((int)i - (int)frames) * 450000;
            if (pass == 1)
                for (unsigned i = 0; i < image[32]; ++i) {
                    const uint8_t *param = fx_param(image, i);
                    params[i] = params[i] == param[13] ? param[12] : param[13];
                }
            CpuStamp begin = cpu_stamp();
            fresh->process(fresh->state, params, signal, frames);
            CpuStamp end = cpu_stamp();
            unsigned span = end.tick - begin.tick;
            unsigned irq = end.interrupts - begin.interrupts;
            unsigned ticks = span > irq ? span - irq : 0;
            if (ticks > modes[DMA48_128].period_ticks) ticks = modes[DMA48_128].period_ticks;
            if (ticks > peak) peak = ticks;
        }
        if (frames == 8) fresh->ticks8 = peak;
        else fresh->ticks16 = peak;
    }
    memset(fresh->state, 0, fx_u16(image+26));
#endif
    FxSetup next = fx_live;
    next.slot[slot] = fresh;
    next.enabled |= 1u << slot;
    next.parallel = parallel;
    return fx_publish(&next);
}

static unsigned fx_toggle(unsigned slot)
{
    FxSetup next = fx_live;
    next.enabled ^= 1u << slot;
    return fx_publish(&next);
}
