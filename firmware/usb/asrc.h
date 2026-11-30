// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

enum { USB_RING = 512, USB_PRIME = 144, USB_MAX_FRAMES = 49 };
#if COMPUTE_WET
enum { USB_READY_FRAMES = 256, USB_READY_TARGET = 96, USB_READY_PRIME = 64 };
#endif
typedef struct {
    uint32_t samples[USB_RING]; // packed signed stereo PCM16
    volatile uint32_t write, read;
    volatile unsigned enabled;
#if COMPUTE_WET
    uint32_t ready[USB_READY_FRAMES]; // converted USB audio, independent of the ALNK half size
    volatile uint32_t produced, consumed;
    unsigned epoch, playing, ready_prime;
    volatile unsigned recover;
#endif
    unsigned rate, phase, primed, underruns, overruns, packets, step;
} UsbStream;
typedef struct {
    float core_hz;
    unsigned anchored, last_sof, elapsed, observed_ms;
    uint32_t start_frames, observed_frames, observations, rejected;
} UsbClock;
typedef struct {
    UsbStream capture, playback;
    UsbClock clock;
    unsigned cadence;
} UsbAudio;

void usb_stream_set(UsbStream *s, unsigned rate, unsigned on);
void usb_clock_sample(UsbClock *c, unsigned sof, uint32_t audio_frames);
void usb_push(UsbStream *s, const uint32_t *samples, unsigned n);
void usb_convert(UsbStream *s, uint32_t *out, unsigned n, float ratio);
unsigned usb_capture_packet(UsbAudio *a, uint32_t *out);

#if COMPUTE_WET
typedef struct {
    unsigned count, phase, step, epoch;
    uint32_t input[68], output[USB_MAX_FRAMES];
} UsbAsrcBlock;
void usb_prepare(UsbStream *s, UsbAsrcBlock *b, float ratio, int offload, unsigned quantum);
void usb_filter_block(UsbAsrcBlock *b);
void usb_publish_block(UsbStream *s, const UsbAsrcBlock *b);
void usb_take_ready(UsbStream *s, uint32_t *out, unsigned n);
#endif
