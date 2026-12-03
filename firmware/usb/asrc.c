// SPDX-License-Identifier: GPL-3.0-only
#include "asrc.h"
#include "usb_coeff.inc"
#define FENCE() __asm__ volatile("" ::: "memory")

// TIMER5 owns lifecycle. Disable first so a preempting ALNK callback observes
// either a complete epoch or a disabled stream. Ring payload needn't be cleared.
void usb_stream_set(UsbStream *s, unsigned rate, unsigned on)
{
    s->enabled = 0;
    FENCE();
    s->read = s->write = s->phase = s->primed = 0;
#if COMPUTE_WET
    ++s->epoch;
    s->produced = s->consumed = s->playing = s->recover = 0;
#endif
    s->rate = rate;
    FENCE();
    s->enabled = on && (rate == 44100 || rate == 48000);
}

void usb_clock_sample(UsbClock *c, unsigned sof, uint32_t frames)
{
    if (!c->anchored) {
        c->anchored = 1;
        c->start_frames = frames;
        c->elapsed = 0;
        c->last_sof = sof;
        c->core_hz = 48000.f;
        return;
    }
    c->elapsed += (sof - c->last_sof) & 2047;
    c->last_sof = sof;
    if (c->elapsed < 512) return;
    c->observed_ms = c->elapsed;
    c->observed_frames = frames - c->start_frames;
    float measured = 1000.f * c->observed_frames / c->elapsed;
    if (measured > 47000.f && measured < 49000.f) {
        c->core_hz += (measured - c->core_hz) * .25f;
        ++c->observations;
    } else ++c->rejected;
    c->start_frames = frames;
    c->elapsed = 0;
}

void usb_push(UsbStream *s, const uint32_t *input, unsigned n)
{
    if (!s->enabled) return;
    uint32_t w = s->write;
    if (n > USB_RING - (w - s->read)) { ++s->overruns; return; }
    if (!s->enabled) return;
    for (unsigned i = 0; i < n; ++i) s->samples[(w+i) & (USB_RING-1)] = input[i];
    FENCE();
    s->write = w+n;
}

static int16_t filter_pcm(int32_t sum)
{
    int32_t v = sum >> 14;
    return v < -32768 ? -32768 : v > 32767 ? 32767 : v;
}

static unsigned filter_stereo(const uint32_t *samples, unsigned mask, unsigned r, unsigned pos,
                              unsigned step, uint32_t *out, unsigned n)
{
    for (unsigned i = 0; i < n; ++i) {
        const short *coeff = usb_coeff[(pos >> 11) & 31];
        uint32_t base = r + (pos >> 16);
        int32_t l = 0, right = 0;
        for (unsigned j = 0; j < 12; ++j) {
            uint32_t v = samples[(base+j) & mask];
            l += (int16_t)v * coeff[j];
            right += (int16_t)(v >> 16) * coeff[j];
        }
        out[i] = (uint16_t)filter_pcm(l) | (uint32_t)(uint16_t)filter_pcm(right) << 16;
        pos += step;
    }
    return pos;
}

static unsigned usb_step(unsigned fill, float ratio)
{
    int error = (int)fill - USB_PRIME;
    if (error < -64) error = -64;
    if (error > 64) error = 64;
    return (unsigned)((int)(65536.f * ratio + .5f) + error);
}

void usb_convert(UsbStream *s, uint32_t *out, unsigned n, float ratio)
{
    if (!n) return;
    uint32_t r = s->read, fill = s->write - r;
    FENCE();
    // Measured clocks supply the feed-forward ratio. A small fill correction
    // removes residual phase error and tolerates variation in packet arrival.
    unsigned step = usb_step(fill, ratio);
    unsigned pos = s->phase;
    if (s->enabled && (s->primed || fill >= USB_PRIME) &&
        fill >= ((pos + (n-1) * step) >> 16) + 12) {
        s->primed = 1;
        s->step = step;
        pos = filter_stereo(s->samples, USB_RING-1, r, pos, step, out, n);
        s->phase = pos & 65535;
        FENCE();
        s->read = r + (pos >> 16);
    } else {
        if (s->primed) {
            ++s->underruns;
            s->read = r+fill;
            s->primed = s->phase = 0;
        }
        for (unsigned i = 0; i < n; ++i) out[i] = 0;
    }
}

unsigned usb_capture_packet(UsbAudio *a, uint32_t *out)
{
    unsigned rate = a->capture.rate;
    a->cadence += rate;
    unsigned n = a->cadence / 1000;
    a->cadence %= 1000;
#if COMPUTE_WET
    usb_take_ready(&a->capture, out, n);
#else
    usb_convert(&a->capture, out, n, a->clock.core_hz / rate);
#endif
    return n;
}

#if COMPUTE_WET
// TIMER5 owns ASRC phase in both directions. Copy just the FIR window so
// endpoint resets and producer wraparound cannot change an in-flight job.
void usb_prepare(UsbStream *s, UsbAsrcBlock *b, float ratio, int offload, unsigned quantum)
{
    b->count = 0;
    unsigned queued = s->produced - s->consumed;
    // Coarse I2S halves consume a whole burst between TIMER5 services.
    // Only the USB return needs a deeper queue for DMA64/128.
    unsigned target = quantum > 48 ? quantum + 48 : USB_READY_TARGET;
    s->ready_prime = quantum > 48 ? quantum + 24 : USB_READY_PRIME;
    if (!s->enabled || queued >= target) return;
    unsigned n = target - queued;
    if (n < 16) return;
    if (n > USB_MAX_FRAMES) n = USB_MAX_FRAMES;
    uint32_t r = s->read, fill = s->write - r;
    if (!s->primed && fill < USB_PRIME) return;
    FENCE();
    unsigned step = usb_step(fill, ratio), pos = s->phase;
    unsigned need = ((pos + (n-1)*step) >> 16) + 12;
    if (fill < need || need > sizeof b->input / sizeof b->input[0]) return;
    if (offload) {
        for (unsigned i = 0; i < need; ++i) b->input[i] = s->samples[(r+i) & (USB_RING-1)];
    } else {
        filter_stereo(s->samples, USB_RING-1, r, pos, step, b->output, n);
    }
    b->phase = pos;
    b->step = s->step = step;
    b->epoch = s->epoch;
    b->count = n;
    pos += n*step;
    s->primed = 1;
    s->phase = pos & 65535;
    FENCE();
    s->read = r + (pos >> 16);
}

void usb_filter_block(UsbAsrcBlock *b)
{
    filter_stereo(b->input, ~0u, 0, b->phase, b->step, b->output, b->count);
}

void usb_publish_block(UsbStream *s, const UsbAsrcBlock *b)
{
    if (!b->count || s->epoch != b->epoch || !s->enabled) return;
    unsigned w = s->produced;
    for (unsigned i = 0; i < b->count; ++i) s->ready[(w+i) & (USB_READY_FRAMES-1)] = b->output[i];
    FENCE();
    s->produced = w + b->count;
}

// ALNK (playback) or EP4 (capture). A missing USB packet only silences USB.
int usb_take_ready(UsbStream *s, uint32_t *out, unsigned n)
{
    unsigned r = s->consumed, fill = s->produced - r;
    FENCE();
    if (!s->recover && fill >= n && (s->playing || fill >= s->ready_prime)) {
        s->playing = 1;
        if (out)
            for (unsigned i = 0; i < n; ++i) out[i] = s->ready[(r+i) & (USB_READY_FRAMES-1)];
        FENCE();
        s->consumed = r + n;
        return 1;
    } else {
        if (s->playing) {
            // A requested route re-prime deliberately retires a valid queue.
            if (!s->recover) ++s->underruns;
            s->playing = 0;
            s->recover = 1;
        }
        if (out)
            for (unsigned i = 0; i < n; ++i) out[i] = 0;
    }
    return 0;
}
#endif
