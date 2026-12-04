// SPDX-License-Identifier: GPL-3.0-only
// Compiled once per LLFX by ettorebox.py with its actual descriptor.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include MODULE_SOURCE
_Static_assert(sizeof(px_engine) == STATE_BYTES, "manifest state must match the port");

int main(void)
{
    px_engine s = {0}, partitioned = {0};
    uint8_t p[LLFX_PROCESS_BYTES] = {0};
    int32_t pcm[64], copy[64];
    const unsigned n = WET ? 32 : 16;
#ifdef OUTPUT_VOLUME
    p[OUTPUT_VOLUME]=50;
#endif
    double energy = 0, held = 0;
    for (unsigned at = 0; at < 262144; at += n) {
        if (!(at % 32768)) {
            for (unsigned c = 0; c < CONTROL_COUNT; ++c) {
                unsigned region = at / 32768;
                p[c] = region == 6 ? 100 : region == 7 ? 0 : (c * 17 + region * 13 + 23) % 101;
            }
        }
        p[16] = WET && (at == 0 || at == 196608);
        if (at == 1024 || at == 65536) ++p[LLFX_FOOT_PRESSES + LLFX_FOOT_UP];
        if (PAD) { p[5]=1; p[LLFX_FOOT_HELD]=at>=1024 && at<131072; }
        for (unsigned i = 0; i < n; ++i) {
            unsigned t = at + i;
            // Multiple notes, attacks, a silent interval after a PAD capture, and ring wrap.
            float x = (t >= 30000 && t < 60000) || (t >= 196608 && t < 229376)
                          ? 0.f
                          : (sinf(t * .0144f) + .4f * sinf(t * .0431f)) * (t % 4096 < 3400 ? .25f : .01f);
            pcm[2 * i] = (int32_t)(x * 8388608.f);
            pcm[2 * i + 1] = pcm[2 * i] / 2;
        }
        memcpy(copy, pcm, n * 2 * sizeof(*pcm));
        llfx_process(&s, p, pcm, n);
        if (WET || AMP)
            llfx_process(&partitioned, p, copy, n);
        else {
            llfx_process(&partitioned, p, copy, n / 2);
            llfx_process(&partitioned, p, copy + n, n / 2);
        }
        assert(!memcmp(copy, pcm, n * 2 * sizeof(*pcm)));
        for (unsigned i = 0; i < 2 * n; ++i) {
            assert(pcm[i] >= -LLFX_BUS_FS && pcm[i] < LLFX_BUS_FS);
            energy += fabs((double)pcm[i]);
            if (at >= 35008 && at < 50000) held += fabs((double)pcm[i]);
            if (WET && at >= 196608 && at < 229376) assert(pcm[i] == 0);
        }
    }
#if TRACKED
    // A scheduler change must still feed the original oscillator the played note.
    for (unsigned i = 0; i < 3; ++i) {
        float hz = i == 0 ? 110.f : i == 1 ? 220.f : 440.f;
        memset(&s, 0, sizeof s);
        memset(p, 50, CONTROL_COUNT);
        p[4] = 0; // isolate the wet TAPE FLUTE voice
        for (unsigned t = 0; t < 24000; t += 8) {
            for (unsigned j = 0; j < 8; ++j)
                pcm[2*j] = pcm[2*j+1] = (int32_t)(800000.f*sinf((t+j)*hz*(6.2831853f/48000.f)));
            llfx_process(&s, p, pcm, 8);
        }
        assert(fabsf(s.syn_f0 - hz) < .025f * hz);
    }
#endif
    assert(energy > 1024);
    if (PAD) assert(held > 100000);
    return 0;
}
