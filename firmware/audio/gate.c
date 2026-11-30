// SPDX-License-Identifier: GPL-3.0-only
#include "gate.h"
#include "raw.h"

const char *const gate_attack_label[] = {"AUTO", "1 ms", "4 ms", "12 ms", "30 ms"};
const char *const gate_release_label[] = {"AUTO", "40 ms", "100 ms", "250 ms", "600 ms"};

// One-pole time constants at the experimental 48 kHz operating point.
static const float attack_coeff[] = {0, .020618f, .005195f, .001735f, .000694f};
static const float release_coeff[] = {0, .000521f, .000208f, .0000833f, .0000347f};

// Peak amplitude in signed 24-bit PCM: 2^23 * 10^(dBFS/20). Slot zero is AUTO.
static const float threshold_pcm[GATE_THRESHOLDS] = {
    0.f,
    529.285f, 747.635f, 1056.063f, 1491.729f, 2107.123f,
    2976.390f, 4204.263f, 5938.680f, 8388.608f, 11849.224f,
    16737.473f, 23642.310f, 33395.650f, 47172.609f, 66633.082f,
    94121.730f, 132950.477f, 187797.541f, 265271.077f, 374705.355f,
    529285.383f, 747635.475f, 1056063.178f, 1491728.889f, 2107123.061f
};

static inline float stereo_peak(const int32_t *detector)
{
    int32_t l = pcm24(detector[0]), r = pcm24(detector[1]);
    float left = l < 0 ? -l : l;
    float right = r < 0 ? -r : r;
    return left > right ? left : right;
}

void gate_process(SmartGate *g, const int32_t *detector, const int32_t *input,
                  int32_t *output, unsigned frames)
{
    const float manual = threshold_pcm[g->threshold];
    // On preset recall the output is still faded down. Seed the detector from
    // this input block, including a note crossing zero at the first sample.
    if (g->prime && frames) {
        float peak = 0.f;
        for (unsigned i = 0; i < 2 * frames; i += 2) {
            float sample = stereo_peak(detector+i);
            if (sample > peak) peak = sample;
        }
        g->envelope = peak;
        g->open = peak > (manual ? manual : 4096.f + 2.5f * g->floor);
        g->gain = g->open ? 1.f : 0.f;
        g->hold = g->open ? 960 : 0;
        g->prime = 0;
    }
    for (unsigned i = 0; i < 2 * frames; i += 2) {
        float peak = stereo_peak(detector+i);
        float previous = g->envelope;
        g->envelope = peak > previous ? peak : previous + .002f * (peak - previous);
        // Track quiet portions, limiting upward movement while notes ring out.
        float floor = g->floor;
        if (g->envelope < floor || g->envelope < (g->open ? 16384.f : 32768.f))
            g->floor += (g->envelope - floor) * (g->envelope < floor ? .001f : g->open ? .000012f : .0001f);
        float threshold = manual ? manual : 4096.f + 2.5f * floor;
        if (g->envelope > threshold) {
            g->open = 1;
            g->hold = 960; // bridge zero crossings and short gaps (20 ms)
        } else if (g->envelope < threshold * .60f) {
            if (g->hold) --g->hold;
            else g->open = 0;
        }
        float target = g->open ? 1.f : 0.f;
        float coeff;
        if (g->open)
            coeff = g->attack ? attack_coeff[g->attack] :
                    (peak > threshold * 2.f ? .125f : .0104f);
        else
            coeff = g->release ? release_coeff[g->release] :
                    (g->envelope > threshold * .2f ? .000087f : .00043f);
        g->gain += (target - g->gain) * coeff;
        if (g->open && g->gain > .99995f) g->gain = 1.f;
        if (!g->open && g->gain < .00001f) g->gain = 0.f;
        output[i] = (int32_t)(pcm24(input[i]) * g->gain);
        output[i+1] = (int32_t)(pcm24(input[i+1]) * g->gain);
    }
}
