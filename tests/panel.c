// SPDX-License-Identifier: GPL-3.0-only
// Exercise the target GPIO decoder, gestures, LCD output and audio routing.
#include "raw.h"
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define BOOT_MODE 5
static int active_mode = BOOT_MODE;
static DmaPair dma = {.mode = &modes[BOOT_MODE]};
#include "../firmware/core/m3_audio.h"

enum { FM1_PA, FM1_PC, FM1_PH };
enum { FM1_DIR, FM1_DIE, FM1_PU, FM1_IN };
static unsigned gpio[3][4];
#define FM1_PR(port, reg) gpio[port][reg]
enum { FM1_TICKS_PER_US = 24, LCD_FONT_HEIGHT = 20, BLK = 0, WHT, GRN, YEL };
static unsigned irq_depth;
static uint32_t ticks = UINT32_MAX - 4000000;
static uint32_t fm1_ticks(void) { return ticks; }
static void fm1_delay_ms(unsigned ms) { ticks += ms * 24000u; }
static void fm1_irq_off(void) { assert(!irq_depth++); }
static void fm1_irq_on(void) { assert(irq_depth-- == 1); }
static char *number(char *out, unsigned n) { return out + sprintf(out, "%u", n); }

static char title[32], note[16], status[24];
static unsigned marker;
static void lcd_rect(unsigned x, unsigned y, unsigned w, unsigned h, unsigned color)
{
    assert(x+w <= 240 && y+h <= 240);
    if (y == 113 && w == 204 && color == BLK) marker = 0;
    if (y == 115 && w == 7) marker = x + 3;
}
static void lcd_text(unsigned x, unsigned y, const char *s, unsigned fg, unsigned bg, unsigned scale)
{
    (void)fg; (void)bg; (void)scale;
    if (x == 12 && y == 46) snprintf(title, sizeof title, "%s", s);
    if (x == 8 && y == 69) snprintf(note, sizeof note, "%s", s);
    if (y == 81) snprintf(status, sizeof status, "%s", s);
}
#include "../firmware/core/m3_panel.h"

// Simulate the target's GPIO polarity, ten-millisecond poll and contact bounce.
static int sample(unsigned pa, unsigned ph, unsigned ms)
{
    gpio[FM1_PA][FM1_IN] = 15 ^ pa;
    gpio[FM1_PH][FM1_IN] = 0x50 ^ ph;
    fm1_delay_ms(ms);
    return panel_poll();
}
static void held(unsigned pa, unsigned ph)
{
    assert(!sample(pa, ph, 10));
    assert(!sample(pa, ph, 10));
}
static void tap(unsigned pa, unsigned ph)
{
    held(pa, ph);
    held(0, 0);
}
static void phase(unsigned v)
{
    gpio[FM1_PC][FM1_IN] = v;
    panel_encoder_tick();
}
static void turn(int dir)
{
    phase(dir > 0 ? 2 : 1); phase(0); phase(dir > 0 ? 1 : 2); phase(3);
    assert(!panel_poll());
}

static void play_a(void)
{
    Master m = {.position = 50, .gain = GAIN_ONE, .target = GAIN_ONE};
    int32_t in[32], out[32];
    for (unsigned frame = 0; tuner.count < TUNE_WINDOW; frame += 16) {
        for (unsigned j = 0; j < 16; ++j) {
            in[2*j] = 0;
            in[2*j+1] = (int32_t)(2000000 * sin((frame+j) * (6.28318530718*110/48000)));
        }
        m3_transfer(&m, in, out, 32);
        if (frame >= RAMP_FRAMES)
            for (unsigned i = 0; i < 32; ++i) assert(out[i] == 0);
    }
    unsigned lags = 0;
    while (!tuner_service(&tuner)) assert(++lags <= TUNE_LAGS);
    panel_render(0);
    assert(!strcmp(note, "A2") && shown_note == 45 && abs(shown_cents) <= 3);
    assert(marker == (unsigned)(120 + 2 * shown_cents));
}
// Small host-only processors exercise the same prepared chain as the pedal.
typedef struct {
    int value, calls;
} TestEffect;

static void add_offset(void *state, int32_t *block, unsigned frames)
{
    TestEffect *effect = state;
    int offset = effect->value + effect->calls++;
    assert(frames == 16);
    for (unsigned i = 0; i < frames * SLOTS; ++i) block[i] += offset;
}

static void multiply(void *state, int32_t *block, unsigned frames)
{
    TestEffect *effect = state;
    ++effect->calls;
    assert(frames == 16);
    for (unsigned i = 0; i < frames * SLOTS; ++i) block[i] *= effect->value;
}

static void test_guitar_chain(void)
{
    TestEffect add = {.value = 12}, gain = {.value = 2}, second = {.value = 3};
    EffectSlot offset = {{add_offset, &add}, 1}, scale = {{multiply, &gain}, 1};
    EffectSlot slots[] = {offset, scale};
    Master m = {.position = 50, .gain = GAIN_ONE, .target = GAIN_ONE};
    int32_t in[32], out[32];
    for (unsigned i = 0; i < 32; ++i) in[i] = (i & 1) ? 0x00ffffe8 : 32 + (int)i;

    in[0] = 0x00800000;
    in[1] = (int32_t)0xff7fffffu;
    assert(effect_chain_prepare(&guitar_chain, 0, 0));
    m3_transfer(&m, in, out, 32);
    for (unsigned i = 0; i < 32; ++i) assert(out[i] == pcm24(in[i]));
    slots[0].enabled = slots[1].enabled = 0;
    assert(effect_chain_prepare(&guitar_chain, slots, 2));
    m3_transfer(&m, in, out, 32);
    for (unsigned i = 0; i < 32; ++i) assert(out[i] == pcm24(in[i]));
    assert(!guitar_chain.count && !gain.calls && !add.calls);

    in[0] = 32;
    in[1] = 0x00ffffe8;
    slots[0] = offset;
    slots[1] = scale;
    assert(effect_chain_prepare(&guitar_chain, slots, 2));
    m3_transfer(&m, in, out, 32);
    for (unsigned i = 0; i < 32; ++i) assert(out[i] == (pcm24(in[i]) + 12) * 2);
    slots[0] = scale;
    slots[1] = offset;
    add.calls = 0;
    assert(effect_chain_prepare(&guitar_chain, slots, 2));
    m3_transfer(&m, in, out, 32);
    for (unsigned i = 0; i < 32; ++i) assert(out[i] == pcm24(in[i]) * 2 + 12);

    // Bypass one of two instances of the same code, then resume its history.
    slots[0] = (EffectSlot){{add_offset, &second}, 1};
    slots[1].enabled = 0;
    assert(effect_chain_prepare(&guitar_chain, slots, 2));
    m3_transfer(&m, in, out, 32);
    for (unsigned i = 0; i < 32; ++i) assert(out[i] == pcm24(in[i]) + 3);
    assert(add.calls == 1 && second.calls == 1);
    slots[1].enabled = 1;
    assert(effect_chain_prepare(&guitar_chain, slots, 2));
    slots[0].instance.process = 0;
    assert(!effect_chain_prepare(&guitar_chain, slots, 2));
    assert(!effect_chain_prepare(&guitar_chain, slots, EFFECT_CHAIN_CAPACITY + 1));
    m3_transfer(&m, in, out, 32);
    for (unsigned i = 0; i < 32; ++i) assert(out[i] == pcm24(in[i]) + 4 + 13);
    assert(add.calls == 2 && second.calls == 2);
    active_mode = BASELINE;
    m3_transfer(&m, in, out, 32);
    for (unsigned i = 0; i < 32; ++i) assert(out[i] == pcm24(in[i]));
    assert(add.calls == 2 && second.calls == 2);
    active_mode = BOOT_MODE;

    // Closed gate -> offset -> quarter-gain Master. Reamp bypasses the guitar.
    gate = (SmartGate){.enabled = 1};
    add.calls = 0;
    assert(effect_chain_prepare(&guitar_chain, &offset, 1));
    m.gain = m.target = GAIN_ONE / 4;
    m3_transfer(&m, in, out, 32);
    for (unsigned i = 0; i < 32; ++i) assert(out[i] == 3);
    reamp = 1;
    m3_transfer(&m, in, out, 32);
    for (unsigned i = 0; i < 32; ++i) assert(out[i] == 0);
    assert(add.calls == 1);
    reamp = 0;

    // A constant audible offset after a closed gate would reveal a late tap
    // or an early mute. play_a checks A2 and both output slots in tuner mode.
    gate.threshold = GATE_THRESHOLDS - 1;
    panel_open_tuner();
    play_a();
    assert(add.calls > 1);
    panel_home();
    tuner_level = RAMP_FRAMES;
    gate = (SmartGate){0};
    tuner = (Tuner){0};
    assert(effect_chain_prepare(&guitar_chain, 0, 0));
    puts("PASS: M4 serial orders, empty/disabled RAW THRU, bypass and independent history, mode fallback, gate -> chain -> Master, reamp isolation, RAW A2 and silent outputs");
}

// Exercise rapid reversal in mid-fade, both polarities, USB DI/post-gate
// and a Master change during silent tuning. The tap still receives raw input.
static void mute_transition(unsigned post_gate)
{
    Master m = {.position = 50, .gain = GAIN_ONE, .target = GAIN_ONE};
    int32_t in[32], out[32];
    for (unsigned i = 0; i < 32; i += 2) { in[i] = 8388607; in[i+1] = -8388608; }
    gate = (SmartGate){.enabled = post_gate, .gain = 1};
    send_gated = post_gate;
    usb_stream_set(&usb_audio.capture, 48000, 1);
    int level = tuner_level = RAMP_FRAMES;
    const unsigned on[] = {1,0,1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0,0,0};
    for (unsigned b = 0; b < sizeof on / sizeof *on; ++b) {
        if (on[b] && !tuning) panel_open_tuner();
        if (!on[b] && tuning) panel_home();
        unsigned write = usb_audio.capture.write;
        m3_transfer(&m, in, out, 32);
        for (unsigned j = 0; j < 16; ++j) {
            if (on[b] && level > 0) --level;
            if (!on[b] && level < RAMP_FRAMES) ++level;
            int32_t left = in[2*j] * level / RAMP_FRAMES, right = in[2*j+1] * level / RAMP_FRAMES;
            assert(out[2*j] == left && out[2*j+1] == right);
            uint32_t packet = usb_audio.capture.samples[(write+j) % USB_RING];
            assert((int16_t)packet == (left >> 8) && (int16_t)(packet >> 16) == (right >> 8));
        }
        usb_audio.capture.read = usb_audio.capture.write;
    }
    m3_transfer(&m, in, out, 32);
    assert(level == RAMP_FRAMES && !memcmp(in, out, sizeof in));
    panel_open_tuner();
    for (unsigned i = 0; i < RAMP_FRAMES; i += 16) m3_transfer(&m, in, out, 32);
    master_set(&m, 25);
    for (unsigned i = 0; i < RAMP_FRAMES; i += 16) m3_transfer(&m, in, out, 32);
    assert(out[0] == 0 && out[1] == 0 && m.position == 25 && !m.clipped);
    panel_home();
    for (unsigned i = 0; i < RAMP_FRAMES; i += 16) m3_transfer(&m, in, out, 32);
    assert(out[30] == in[30]/4 && out[31] == in[31]/4);
    usb_stream_set(&usb_audio.capture, 48000, 0);
    send_gated = gate.enabled = 0;
}

int main(void)
{
    gpio[FM1_PA][FM1_IN] = 15;
    gpio[FM1_PC][FM1_IN] = 3;
    gpio[FM1_PH][FM1_IN] = 0x50;
    panel_init();
    test_guitar_chain();
    for (unsigned reg = FM1_DIR; reg <= FM1_PU; ++reg)
        assert(gpio[FM1_PA][reg] == 15 && gpio[FM1_PC][reg] == 3 && gpio[FM1_PH][reg] == 0x50);

    phase(2); phase(3); phase(0); phase(3); // bounce and a skipped phase
    assert(!panel_poll() && service == GATE_SERVICE);
    tap(0, 1u<<4);
    assert(page == SETTINGS && field == GATE_ON);
    turn(1);
    assert(field == THRESHOLD && !strcmp(panel_value(), "AUTO"));
    tap(0, 1u<<6);
    assert(page == EDIT_VALUE);
    for (unsigned i = 0; i < GATE_THRESHOLDS+2; ++i) turn(1);
    assert(!strcmp(panel_value(), "-12 dBFS"));
    for (unsigned i = 0; i < GATE_THRESHOLDS+2; ++i) turn(-1);
    assert(!strcmp(panel_value(), "AUTO"));
    turn(1);
    assert(!strcmp(panel_value(), "-84 dBFS"));
    tap(0, 1u<<4);
    turn(1);
    tap(0, 1u<<4);
    turn(1);
    assert(field == ATTACK && gate.attack == 1 && !gate.release && gate.threshold == 1);
    tap(KEY_HOME, 0);
    assert(page == PLAY);
    tap(KEY_FX, 0);
    assert(gate.enabled);
    tap(KEY_FX, 0);
    assert(!gate.enabled);

    held(FOOT_DOWN, 0);
    held(FEET, 0);
    assert(!sample(FEET, 0, 690) && page == PLAY);
    assert(!sample(FEET, 0, 10) && tuning && page == TUNER);
    held(FOOT_UP, 0);
    held(0, 0);
    assert(page == TUNER && service == GATE_SERVICE);
    panel_render(0);
    assert(!strcmp(title, "TUNER") && !strcmp(note, "--") && !strcmp(status, "Listening") && !marker);
    play_a();
    tap(FOOT_DOWN, 0);
    assert(page == PLAY && !tuning);
    turn(1);
    assert(service == TUNER_SERVICE);
    tap(0, 1u<<6);
    panel_render(0);
    assert(shown_note == -1 && !strcmp(note, "--") && !marker);
    play_a();
    tap(0, 1u<<4);

    turn(1);
    tap(0, 1u<<4);
    assert(service == USB_SERVICE && field == USB_SEND);
    tap(0, 1u<<4);
    turn(1);
    assert(send_gated);
    tap(0, 1u<<4);
    turn(1);
    tap(0, 1u<<4);
    turn(1);
    assert(reamp);
    turn(-1);
    assert(!reamp);
    tap(KEY_HOME, 0);

    mute_transition(0);
    mute_transition(1);

    active_mode = BASELINE;
    held(KEY_HOME, 0);
    assert(!sample(KEY_HOME, 0, 710) && page == TUNER && !tuning);
    assert(!sample(KEY_HOME, 0, 2500));
    panel_render(0);
    assert(!strcmp(status, "Mode limit"));
    held(0, 0);
    assert(page == TUNER);
    tap(KEY_HOME, 0);
    active_mode = BOOT_MODE;
    processed_load = LOAD_TUNER;
    m3_record_response(dma.mode->period_ticks);
    held(FEET, 0);
    assert(!sample(FEET, 0, 720) && !tuning);
    panel_render(0);
    assert(!strcmp(status, "Load limit"));
    held(0, 0);
    tap(KEY_HOME, 0);

    held(ROM_KEYS, 0);
    assert(!sample(ROM_KEYS, 0, 1990));
    assert(sample(ROM_KEYS, 0, 10));
    puts("PASS: PARA quadrature and both push contacts, Threshold bounds, independent Attack/Release, USB routing, tuner foot chord, muted A2 meter, analog/USB ramps, unity restore, mode/load and ROM gestures");
}
