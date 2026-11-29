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

void usb_convert(UsbStream *s, uint32_t *out, unsigned n, float ratio)
{
    if (!n) return;
    uint32_t r = s->read, fill = s->write - r;
    FENCE();
    // Measured clocks supply the feed-forward ratio. A small fill correction
    // removes residual phase error and tolerates variation in packet arrival.
    int error = (int)fill - USB_PRIME;
    if (error < -64) error = -64;
    if (error > 64) error = 64;
    unsigned step = (unsigned)((int)(65536.f * ratio + .5f) + error);
    unsigned pos = s->phase;
    if (s->enabled && (s->primed || fill >= USB_PRIME) &&
        fill >= ((pos + (n-1) * step) >> 16) + 12) {
        s->primed = 1;
        s->step = step;
        for (unsigned i = 0; i < n; ++i) {
            const short *coeff = usb_coeff[(pos >> 11) & 31];
            uint32_t base = r + (pos >> 16);
            int32_t l = 0, right = 0;
            for (unsigned j = 0; j < 12; ++j) {
                uint32_t v = s->samples[(base+j) & (USB_RING-1)];
                l += (int16_t)v * coeff[j];
                right += (int16_t)(v >> 16) * coeff[j];
            }
            out[i] = (uint16_t)filter_pcm(l) | (uint32_t)(uint16_t)filter_pcm(right) << 16;
            pos += step;
        }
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
    usb_convert(&a->capture, out, n, a->clock.core_hz / rate);
    return n;
}
