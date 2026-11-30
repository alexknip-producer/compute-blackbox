// SPDX-License-Identifier: GPL-3.0-only
#include "gate.h"
#include "tuner.h"
#include "asrc.h"

#if COMPUTE_M4
#include "effect_route.h"
static EffectRoute guitar_route;
enum { LOAD_EFFECTS = 32 };
#else
enum { LOAD_EFFECTS = 0 };
#endif

static SmartGate gate;
static unsigned tuning, reamp, send_gated;
static Tuner tuner;
static UsbAudio usb_audio;
// Audio callback owns the fade. Its 0..128 level fits signed 24-bit PCM
// multiplication in int32_t and reaches both endpoints exactly.
static int tuner_level = RAMP_FRAMES;
static int32_t tuner_scale(int32_t sample, int level)
{
    return pcm24(sample) * level / RAMP_FRAMES;
}

enum { LOAD_GATE = 1, LOAD_TUNER = 2, LOAD_IN = 4, LOAD_OUT = 8, LOAD_REAMP = 16 };
static volatile unsigned m3_response[32 + LOAD_EFFECTS];
static unsigned processed_load;

static unsigned m3_load(void)
{
    unsigned load = 0;
#if COMPUTE_M4
    if (guitar_route.count) load = LOAD_EFFECTS;
#endif
    return load | (gate.enabled ? LOAD_GATE : 0) | (tuning ? LOAD_TUNER : 0) |
           (usb_audio.capture.enabled ? LOAD_IN : 0) |
           (usb_audio.playback.enabled ? LOAD_OUT : 0) | (reamp ? LOAD_REAMP : 0);
}
static int m3_available(void)
{
    return active_mode == BOOT_MODE && dma.mode && dma.mode->rate == 48000 &&
#if COMPUTE_M5
           (dma.mode->frames == 16 || dma.mode->frames == 32 || dma.mode->frames == 64);
#else
           dma.mode->frames == 16;
#endif
}

// Experimental admission. A known over-budget response rejects reactivation;
// physical boundary timing and qualification are tracked independently by M2.
static int m3_admit(unsigned load)
{
    return m3_available() && m3_response[load] <= dma.mode->period_ticks * 7 / 10;
}

static void m3_record_response(unsigned ticks)
{
    if (ticks > m3_response[processed_load]) m3_response[processed_load] = ticks;
}

static void m3_slice(Master *m, const int32_t *rx, int32_t *tx, unsigned words)
{
    unsigned frames = words / 2;
    const int32_t *raw = rx;
    processed_load = m3_available() ? m3_load() : 0;
    int target = processed_load & LOAD_TUNER ? 0 : RAMP_FRAMES;
    int step = (target > tuner_level) - (target < tuner_level);
    if (processed_load & LOAD_TUNER) tuner_tap(&tuner, raw, frames);
    if (processed_load & LOAD_GATE) {
        gate_process(&gate, raw, raw, tx, frames);
        rx = tx;
    }
    uint32_t packet[16]; // USB processing operates on at most 16 stereo frames per call.
    if (processed_load & LOAD_IN) {
        const int32_t *send = send_gated ? rx : raw;
        int level = tuner_level;
        for (unsigned i = 0; i < frames; ++i) {
            if (level != target) level += step;
            int32_t left = send[2*i], right = send[2*i+1];
            if (level != RAMP_FRAMES) {
                left = tuner_scale(left, level);
                right = tuner_scale(right, level);
            }
            packet[i] = (uint16_t)(left >> 8) | (uint32_t)(uint16_t)(right >> 8) << 16;
        }
        usb_push(&usb_audio.capture, packet, frames);
    }
    if (processed_load & LOAD_OUT)
        usb_convert(&usb_audio.playback, packet, frames,
                    usb_audio.playback.rate / usb_audio.clock.core_hz);
    if (processed_load & LOAD_REAMP) {
        for (unsigned i = 0; i < frames; ++i) {
            uint32_t v = processed_load & LOAD_OUT ? packet[i] : 0;
            tx[2*i] = (int16_t)v * 256;
            tx[2*i+1] = (int16_t)(v >> 16) * 256;
        }
        rx = tx;
    }
#if COMPUTE_M4
    else if (processed_load & LOAD_EFFECTS) {
        effect_route_process(&guitar_route, rx, tx, frames);
        rx = tx;
    }
#endif
    // Fade after route selection so the physical outputs also mute during reamp.
    // Master still tracks knob movements and detects clipping on the audible signal.
    if (target != RAMP_FRAMES || tuner_level != RAMP_FRAMES) {
        if (!tuner_level && !target) {
            for (unsigned i = 0; i < words; ++i) tx[i] = 0;
        } else {
            for (unsigned i = 0; i < words; i += 2) {
                if (tuner_level != target) tuner_level += step;
                tx[i] = tuner_scale(rx[i], tuner_level);
                tx[i+1] = tuner_scale(rx[i+1], tuner_level);
            }
        }
        rx = tx;
    }
    raw_transfer(m, rx, tx, words);
}

void m3_transfer(Master *m, const int32_t *rx, int32_t *tx, unsigned words)
{
#if COMPUTE_M5
    // Preserve the LLFX ABI and the USB/gate/tuner scratch bounds. Consume
    // each hardware half immediately in chronological 16-frame slices.
    while (words > EFFECT_FRAMES * SLOTS) {
        m3_slice(m, rx, tx, EFFECT_FRAMES * SLOTS);
        rx += EFFECT_FRAMES * SLOTS;
        tx += EFFECT_FRAMES * SLOTS;
        words -= EFFECT_FRAMES * SLOTS;
    }
#endif
    m3_slice(m, rx, tx, words);
}
