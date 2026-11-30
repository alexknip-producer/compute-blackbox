// SPDX-License-Identifier: GPL-3.0-only
// GPIO, LCD, USB registers and the instruction runner replace target hardware.
#define main m4_panel_regression
#include "panel.c"
#undef main
#if COMPUTE_M6
#include "m6_nor.h"
#endif
#include "../firmware/core/m5_upload.h"
#include "../firmware/core/m5_cpu.h"
#define FELUCCA_OTA 1
#define FELUCCA_CDC 0
#if COMPUTE_M6
#define FELUCCA_ID "BlackBox_972"
#else
#define FELUCCA_ID "BlackBox_970"
#endif
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#include "../firmware/hardware/bsp/usb.c"
#include "../firmware/hardware/bsp/ota.c"
#include "../firmware/usb/m5_service.h"
static uint32_t ota_now_ms(void) { return ticks / 24000; }
static void ota_idle(void) { assert(0); }
static int ota_erase(uint32_t o) { (void)o; abort(); }
static int ota_prog(uint32_t o, const void *p, uint32_t n) { (void)o; (void)p; (void)n; abort(); }
static int ota_fread(uint32_t o, void *p, uint32_t n) { (void)o; (void)p; (void)n; abort(); }
static void ota_show(uint32_t step, int32_t code) { (void)step; (void)code; abort(); }
static void ota_commit(const uint8_t *p) { (void)p; abort(); }

#if COMPUTE_M6
uint8_t _llfx_banks[FX_POOL_BYTES] __attribute__((aligned(16)));
#else
uint8_t _llfx_banks[FX_BANKS][FX_CAPACITY] __attribute__((aligned(16)));
#endif
void model_init(LlfxProcess *(*bind)(const uint8_t *, unsigned, unsigned))
{
    host_bind = bind;
    gpio[FM1_PA][FM1_IN] = 15;
    gpio[FM1_PC][FM1_IN] = 3;
    gpio[FM1_PH][FM1_IN] = 0x50;
    panel_init();
    usb.config = 1;
#if COMPUTE_M6
    store_supported = 1;
    paused = 1;
    assert(store_boot_read() == 0);
    paused = 0;
#endif
}

unsigned model_wire(const uint8_t *in, unsigned size, uint8_t *reply)
{
    for (unsigned i = 0; i < size;) {
        unsigned n = size-i > 3 ? 3 : size-i;
        unsigned pkt = i+n < size ? 4 : 4+n;
        for (unsigned j = 0; j < n; ++j) pkt |= (uint32_t)in[i++] << (8+8*j);
        midi_in_event(pkt);
    }
    fx_service();
    unsigned len = 0;
    while (so_r != so_w) {
        unsigned pkt = sx_out_q[so_r++ % SXQ];
        unsigned cin = pkt & 15;
        unsigned count = cin == 4 || cin == 7 ? 3 : cin-4;
        for (unsigned j = 0; j < count; ++j) { assert(len < 192); reply[len++] = pkt >> (8+8*j); }
    }
    return len;
}

void model_block(const int32_t *in, int32_t *out)
{
    Master unity = {.position = 50, .gain = GAIN_ONE, .target = GAIN_ONE};
    m3_transfer(&unity, in, out, 32);
}

// Compare a whole hardware half to contiguous ABI-size calls on the same
// initialized route, including all private filter histories and a Master ramp.
void model_halves(void)
{
    int32_t in[MAX_FRAMES * 2], expected[MAX_FRAMES * 2], out[MAX_FRAMES * 2];
    unsigned words = dma.mode->words;
    FxInstance before[FX_BANKS], after[FX_BANKS];
    memcpy(before, fx_instances, sizeof before);
    Master reference = {.gain = GAIN_ONE, .position = 50};
    master_set(&reference, 47);
    Master actual = reference;
    for (unsigned i = 0; i < words; ++i) in[i] = (int32_t)(i*i*599u) - 30000;
    for (unsigned i = 0; i < words; i += 2*EFFECT_FRAMES)
        m3_transfer(&reference, in+i, expected+i, 2*EFFECT_FRAMES);
    memcpy(after, fx_instances, sizeof after);
    memcpy(fx_instances, before, sizeof before);
    m3_transfer(&actual, in, out, words);
    assert(!memcmp(out, expected, words*sizeof *out));
    assert(!memcmp(after, fx_instances, sizeof after) && !memcmp(&actual, &reference, sizeof actual));
    memcpy(fx_instances, before, sizeof before);
}

// Exercise real encoder detents, both PARA contacts and foot release/chord logic.
void model_parameter(unsigned index, unsigned desired)
{
    assert(page == FX_VIEW);
    while (fx_field != index) turn(1);
    tap(0, 1u<<4);
    assert(page == FX_EDIT);
    FxInstance *inst = fx_live.slot[fx_selected];
    for (unsigned i = 0; inst->value[index] != desired; ++i) {
        assert(i < 256);
        turn(inst->value[index] < desired ? 1 : -1);
    }
    tap(0, 1u<<6);
    assert(page == FX_VIEW);
}
void model_foot(unsigned key) { tap(key, 0); }
unsigned model_mask(void) { return fx_live.enabled; }
unsigned model_value(unsigned s, unsigned p) { return fx_live.slot[s]->value[p]; }
unsigned model_shared(void) { return fx_live.slot[0]->image == fx_live.slot[1]->image; }
unsigned model_split(void) { return guitar_route.scratch != NULL; }
void model_state(unsigned s, void *out) { memcpy(out, fx_live.slot[s]->state, FX_STATE); }

void model_tuner(void)
{
    unsigned mask = fx_live.enabled;
    // With both a closed gate and a silent effect output, A2 only exists at RAW INPUT.
    gate = (SmartGate){.enabled = 1};
    held(FOOT_DOWN, 0); held(FEET, 0);
    assert(!sample(FEET, 0, 710) && tuning && page == TUNER);
    held(FOOT_UP, 0); held(0, 0);
    play_a();
    tap(FOOT_DOWN, 0);
    assert(!tuning && page == PLAY && fx_live.enabled == mask);
    gate = (SmartGate){0};
    int32_t in[32] = {0}, out[32];
    for (unsigned i = 0; i < RAMP_FRAMES; i += 16) model_block(in, out);
}
void model_cpu(void)
{
    CpuWindow w = {.start = UINT32_MAX-100u};
    CpuStamp a = {w.start, UINT32_MAX-1000u};
    CpuStamp b = {a.tick+18000000, a.interrupts+6000000};
    cpu_idle_interval(&w, a, b);
    assert(cpu_read(&w, a.tick+23999999) == -1);
    assert(cpu_read(&w, a.tick+24000000) == 50);
    assert(cpu_read(&w, w.start+24000000) == 100);
    a = (CpuStamp){w.start, 0}; b = (CpuStamp){w.start+24000000, 0};
    cpu_idle_interval(&w, a, b);
    assert(cpu_read(&w, b.tick) == 0);
}
void model_screen(const char *name, const char *state, const char *value)
{
    panel_render(0);
    assert(!strcmp(fx_title, name) && !strcmp(note, state) && !strcmp(fx_value, value));
}
void model_cpu_screen(void)
{
    tap(KEY_HOME, 0);
    cpu0_percent = 37;
    panel_render(0);
    assert(!strcmp(bottom, "CPU0 37%  CPU1 0%"));
    while (service != CPU_SERVICE) turn(1);
    tap(0, 1u<<4);
    panel_render(0);
    assert(!strcmp(fx_title, "CPU usage") && !strcmp(note, "Peak --"));
    assert(!strcmp(fx_value, "CPU0 37%  CPU1 0%"));
    uint32_t begin = UINT32_MAX - 200;
    dma_meter_block(begin, begin+300, 8000);
    dma_meter_block(begin+7900, begin+7900+400, 8000);
    dma_meter_block(begin+16000, begin+16100, 8000);
    assert(dma_meter.peak == 400 && dma_meter.gap == 7600);
    panel_render(0);
    assert(!strcmp(note, "Peak 17 us") && !strcmp(gap_text, "Gap est 316 us"));
    AudioStats st = {.faults = 7};
    dma.stats = &st;
    unsigned mask = fx_live.enabled;
    tap(0, 1u<<4);
    assert(dma_meter.fault_base == 7 && st.faults == 7 && fx_live.enabled == mask);
    panel_render(0);
    assert(!strcmp(note, "Peak --") && !strcmp(gap_text, "Gap est --"));
    tap(KEY_HOME, 0);
    assert(page == PLAY);
    dma.stats = NULL;
}

#if COMPUTE_M6
void model_damage(void)
{
    assert(library.entries[0].id);
    for (unsigned s = 2; s < STORE_SECTORS; ++s) {
        if (library.owner[s] == 1) { nor[store_addr(s)+64] ^= 1; return; }
    }
    assert(0);
}
void model_read_failure(unsigned fail) { fail_read = fail; }
void model_cold(void)
{
    fx_live = (FxSetup){0};
    memset(_llfx_banks, 0, sizeof _llfx_banks);
    memset(fx_instances, 0, sizeof fx_instances);
    memset(&fx_upload, 0, sizeof fx_upload);
    memset(fx_transfer, 0, sizeof fx_transfer);
    memset(&library, 0, sizeof library);
    store_ready = 0;
    guitar_route = (EffectRoute){0};
    page = PLAY;
    service = GATE_SERVICE;
    paused = 1;
    unsigned n = store_boot_read();
    paused = 0;
    store_boot_play(n);
}
#endif
