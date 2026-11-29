// SPDX-License-Identifier: GPL-3.0-only
#include "gate.h"
#include "tuner.h"
#include "asrc.h"

static SmartGate gate;
static unsigned tuning, reamp, send_gated;
static Tuner tuner;
static UsbAudio usb_audio;
enum { LOAD_GATE = 1, LOAD_TUNER = 2, LOAD_IN = 4, LOAD_OUT = 8, LOAD_REAMP = 16 };
static volatile unsigned m3_response[32];
static unsigned processed_load;

static unsigned m3_load(void)
{
    return (gate.enabled ? LOAD_GATE : 0) | (tuning ? LOAD_TUNER : 0) |
           (usb_audio.capture.enabled ? LOAD_IN : 0) |
           (usb_audio.playback.enabled ? LOAD_OUT : 0) | (reamp ? LOAD_REAMP : 0);
}
static int m3_available(void)
{
    return active_mode == BOOT_MODE && dma.mode && dma.mode->rate == 48000 &&
           dma.mode->frames == 16;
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

void m3_transfer(Master *m, const int32_t *rx, int32_t *tx, unsigned words)
{
    unsigned frames = words / 2;
    const int32_t *raw = rx;
    processed_load = m3_available() ? m3_load() : 0;
    if (processed_load & LOAD_TUNER) tuner_tap(&tuner, raw, frames);
    if (processed_load & LOAD_GATE) {
        gate_process(&gate, raw, raw, tx, frames);
        rx = tx;
    }
    uint32_t packet[16]; // M3 admission limits the audio half to 16 stereo frames.
    if (processed_load & LOAD_IN) {
        const int32_t *send = send_gated ? rx : raw;
        for (unsigned i = 0; i < frames; ++i)
            packet[i] = (uint16_t)(pcm24(send[2*i]) >> 8) |
                        (uint32_t)(uint16_t)(pcm24(send[2*i+1]) >> 8) << 16;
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
    raw_transfer(m, rx, tx, words);
}
