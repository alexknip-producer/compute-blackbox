// SPDX-License-Identifier: GPL-3.0-only
// Drive production graph publication, ALNK startup/rollback and USB admission
// against the existing register models. Simulated ticks are test inputs.
#include "activation.c"
#include "llfx.h"
static unsigned slices, simulated_slice_ticks, startup_ticks_16;
static void counted_kentaur(void *state, const uint8_t *values, int32_t *pcm, unsigned n)
{
    assert(n == EFFECT_FRAMES);
    ++slices;
    clock_ticks += simulated_slice_ticks;
    if (!irqs && dma.mode && dma.mode->frames == 16) clock_ticks += startup_ticks_16;
    llfx_process(state, values, pcm, n);
}
#define FX_POOL_BYTES 86016
uint8_t _llfx_banks[FX_POOL_BYTES] __attribute__((aligned(16)));
#define FX_BIND(code, size, offset) counted_kentaur
#define FX_CODE_SYNC() ((void)0)
#include "../firmware/core/m5_runtime.h"
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#include "../firmware/hardware/bsp/usb.c"

enum { GATE_SERVICE };
static unsigned fx_selected, service;
static void panel_home(void) {}
static void panel_effect_open(unsigned slot) { fx_selected = slot; }
#include "m6_nor.h"

static uint32_t ota_crc16(const uint8_t *bytes, uint32_t size, uint32_t crc)
{
    while (size--) {
        crc ^= (unsigned)*bytes++ << 8;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = ((crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0)) & 0xffff;
    }
    return crc;
}

static void run_periods(unsigned periods)
{
    unsigned begin = clock_ticks;
    while (clock_ticks - begin < periods * period) fm1_ticks();
}

static void check_mode(const char *graph, unsigned frames, unsigned margin)
{
    assert(irqs && running && !masked && m3_available());
    assert(dma.mode->frames == frames && dma.mode->rate == 48000);
    assert(adaptive_headroom == margin);
    printf("%s: DMA%u, estimated headroom %u%%, %s\n", graph, frames, margin, adaptive_reason);
}

static void check_slices(void)
{
    FxInstance before[FX_BANKS], after[FX_BANKS];
    int32_t pcm[2*MAX_FRAMES] = {0}, expected[2*MAX_FRAMES], out[2*MAX_FRAMES];
    Master m = {.gain = GAIN_ONE};
    unsigned words = dma.mode->words;
    for (unsigned i = 0; i < words; ++i) pcm[i] = (int)i*123456 - 6800000;
    memcpy(before, fx_instances, sizeof before);
    for (unsigned i = 0; i < words; i += 2*EFFECT_FRAMES)
        m3_transfer(&m, pcm+i, expected+i, 2*EFFECT_FRAMES);
    memcpy(after, fx_instances, sizeof after);
    memcpy(fx_instances, before, sizeof before);
    m3_transfer(&m, pcm, out, words);
    assert(!memcmp(out, expected, words*sizeof *out));
    assert(!memcmp(fx_instances, after, sizeof after));
}

static void set_interface(unsigned interface, unsigned on)
{
    const uint8_t setup[8] = {1, 11, on, 0, interface, 0, 0, 0};
    memcpy(ep0buf, setup, sizeof setup);
    endpoint_regs[0][1] = 1;
    ep0_service();
    assert(endpoint_regs[0][1] == 0x48);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    FILE *file = fopen(argv[1], "rb");
    assert(file);
    unsigned n = fread(fx_transfer, 1, sizeof fx_transfer, file);
    assert(feof(file) && !fclose(file));
    require_drained = 1;
    assert(fx_publish(&fx_live) == FX_OK);
    check_mode("Empty", 16, 79);
    memset(nor, 0xff, sizeof nor);
    store_supported = 1;
    assert(store_edit(fx_u32(fx_transfer+12), fx_transfer, n, 0) == FX_OK);
    assert(store_pause_audio() == DMA48_16);
    // Cold restore sees only the stored directory and payload.
    fx_live = (FxSetup){0};
    guitar_route = (EffectRoute){0};
    memset(fx_transfer, 0, sizeof fx_transfer);
    unsigned restored = store_boot_read();
    assert(restored == n);
    store_boot_play(restored);
    check_mode("One KENTAUR", 16, 67);
    unsigned initial_opens = opens;
    FxInstance *first = fx_live.slot[0];
    first->value[0] = 62;
    first->state[FX_STATE / 4 - 1] = 0x635aac; // outside KENTAUR private bytes
    assert(fx_install(fx_transfer, n, 1, 0) == FX_OK);
    check_mode("Two serial", 16, 55);
    FxInstance *second = fx_live.slot[1];
    check_slices();
    uint32_t history[FX_STATE / 4];
    memcpy(history, second->state, sizeof history);
    assert(fx_install(fx_transfer, n, 1, 1) == FX_OK);
    assert(second == fx_live.slot[1] && !memcmp(history, second->state, sizeof history));
    check_mode("Two parallel", 16, 53);
    assert(opens == initial_opens);
    usb.up = usb.config = 1;
    uac_defaults();
    set_interface(UAC_AS_IF, 1);
    set_interface(UAC_ASO_IF, 1);
    assert(adaptive_usb_request == (LOAD_IN | LOAD_OUT));
    usb_audio.clock.anchored = 1;
    usb_audio.clock.start_frames = 0xf0000000u;
    master_ramp(&master, 75);
    amp = 1;
    run_periods(10);
    assert(master.gain > GAIN_ONE && !master.remaining);
    adaptive_service();
    check_mode("Two parallel + duplex 44.1 kHz", 32, 31);
    assert(store_audio_restarted && !amp && !master.gain && !master.remaining);
    assert(!usb_audio.clock.anchored && usb_audio.capture.enabled && usb_audio.playback.enabled);
    assert(uac.alt && uo.alt && usb_audio.capture.rate == 44100);
    common_regs[S_FRAME1] = 1;
    for (unsigned i = 0; i < 20; ++i) usb_poll();
    assert(usb_audio.clock.anchored && usb_audio.clock.start_frames == dma.stats->events[RX]*32);
    // Advance a full SOF measurement window through the real TIMER5 poll.
    unsigned sof = 1;
    for (unsigned i = 0; i < 52; ++i) {
        run_periods(15); // 480 core frames per 10 ms at DMA32
        sof += 10;
        common_regs[S_FRAME1] = sof & 255;
        common_regs[S_FRAME2] = sof >> 8;
        for (unsigned j = 0; j < 20; ++j) {
            endpoint_regs[4][1] = 0;
            usb_poll();
        }
    }
    assert(usb_audio.clock.observed_ms == 520 && usb_audio.clock.observed_frames == 24960);
    assert(usb_audio.clock.core_hz == 48000 && !usb_audio.clock.rejected);
    check_slices();
    // Isolated failures do not flap. Three within the recovery window queue
    // one foreground escalation, including faults with no completed pair.
    short_rx = 1;
    run_periods(1);
    short_rx = 0;
    run_periods(40);
    assert(!adaptive_pending);
    short_rx = 1;
    run_periods(4);
    short_rx = 0;
    assert(adaptive_pending && dma.mode->frames == 32);
    adaptive_service();
    check_mode("Same graph after DMA32 faults", 64, 32);
    check_slices();
    unsigned steady = opens;
    for (unsigned i = 0; i < 100; ++i) adaptive_service();
    assert(opens == steady && first == fx_live.slot[0] && first->value[0] == 62);
    assert(first->state[FX_STATE / 4 - 1] == 0x635aac);

    fail_open = 1;
    assert(fx_toggle(1) == FX_MODE); // failed downshift rolls back at 48 kHz
    assert(dma.mode->frames == 64 && fx_live.enabled == 3 && running && !masked);
    assert(fx_toggle(1) == FX_OK);
    check_mode("One active + dry parallel branch + duplex", 16, 40);
    memcpy(history, second->state, sizeof history);
    check_slices();
    assert(!memcmp(history, second->state, sizeof history));
    set_interface(UAC_ASO_IF, 0);
    set_interface(UAC_AS_IF, 0);
    adaptive_service();
    check_mode("One active + dry parallel branch after USB off", 16, 65);
    assert(fx_toggle(1) == FX_OK);
    check_mode("Two parallel again", 16, 53);
    FxSetup empty = {0};
    assert(fx_publish(&empty) == FX_OK);
    check_mode("Removed", 16, 79);

    // Budget boundary requiring DMA64. This is injected slice demand.
    first->slice_ticks = 176 * FM1_TICKS_PER_US;
    FxSetup heavy = {.slot = {first}, .enabled = 1};
    assert(fx_publish(&heavy) == FX_OK);
    check_mode("176 us module slice", 64, 30);
    simulated_slice_ticks = 6000;
    run_periods(5);
    simulated_slice_ticks = 0;
    assert(adaptive_pending);
    adaptive_service();
    assert(active_mode < 0 && !running && masked && !amp);
    steady = opens;
    adaptive_service();
    assert(opens == steady);
    assert(fx_publish(&empty) == FX_OK);
    check_mode("Recovered empty", 16, 79);
    assert(drain_and_stop());
    startup_ticks_16 = modes[DMA48_16].period_ticks;
    assert(fx_install(fx_transfer, n, 0, 0) == FX_OK);
    startup_ticks_16 = 0;
    assert(active_mode == DMA48_32 && !strcmp(adaptive_reason, "16: DMA faults"));
    fail_open = 2;
    assert(fx_publish(&empty) == FX_MODE && active_mode < 0 && !amp && masked);
    assert(fx_publish(&empty) == FX_OK);
    assert(drain_and_stop() && !heap_bytes && opens == closes && slices);
    puts("PASS: graph admission, native KENTAUR state/PCM, USB epoch, rollback and bounded escalation");
}
