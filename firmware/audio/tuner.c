// SPDX-License-Identifier: GPL-3.0-only
#include "raw.h"
#include "tuner.h"

// Experimental 48 kHz / DMA16. Average eight RAW INPUT samples for one
// 6 kHz analysis sample. Select the stronger stereo slot before decimation.
void tuner_tap(Tuner *t, const int32_t *rx, unsigned frames)
{
    unsigned n = t->count;
    if (n == TUNE_WINDOW) return;
    for (unsigned i = 0; i + 8 <= frames && n < TUNE_WINDOW; i += 8) {
        int32_t l = 0, r = 0;
        for (unsigned j = i; j < i + 8; ++j) {
            l += pcm24(rx[2*j]);
            r += pcm24(rx[2*j+1]);
        }
        int32_t v = (l < 0 ? -l : l) >= (r < 0 ? -r : r) ? l : r;
        t->window[n++] = v / 2048;
    }
    __asm__ volatile("" ::: "memory");
    t->count = n;
}

static void set_pitch(Tuner *t, float hz)
{
    float ref = 440.f;
    int note = 69;
    const float step = 1.059463094f, half = 1.029302237f;
    while (hz > ref * half) { ref *= step; ++note; }
    while (hz * half < ref) { ref /= step; --note; }
    // Second-order log expansion on +/- half a semitone.
    float delta = hz / ref - 1.f;
    float cents = 1731.234f * delta * (1.f - .5f * delta);
    t->note = note;
    t->cents = (int)(cents + (cents < 0 ? -.5f : .5f));
}

// One YIN difference lag per foreground call keeps the panel and updater responsive.
int tuner_service(Tuner *t)
{
    if (t->count != TUNE_WINDOW) return 0;
    unsigned lag = ++t->lag;
    float difference = 0;
    for (unsigned i = 0; i < TUNE_COMPARE; ++i) {
        float d = t->window[i] - t->window[i + lag];
        difference += d * d;
    }
    t->sum += difference;
    float value = t->sum > 0.f ? difference * lag / t->sum : 1.f;
    if (lag > 4 && t->previous_score < .15f && difference >= t->previous &&
        t->sum > lag * TUNE_COMPARE * 16.f) {
        float curve = t->before + difference - 2.f * t->previous;
        float offset = curve > 0.f ? .5f * (t->before - difference) / curve : 0.f;
        set_pitch(t, 6000.f / (lag - 1.f + offset));
    } else if (lag == TUNE_LAGS) {
        t->note = -1;
        t->cents = 0;
    } else {
        t->before = t->previous;
        t->previous = difference;
        t->previous_score = value;
        return 0;
    }
    t->sum = 0;
    t->lag = 0;
    t->before = t->previous = 1.f;
    __asm__ volatile("" ::: "memory");
    t->count = 0;
    return 1;
}
