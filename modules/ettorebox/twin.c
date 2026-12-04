// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#define STAGES 1
#include "amp.h"

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float gain = f01(q[0]);
    float userg = 0.3f + gain * gain * 3.2f;

    valve(e, 0, 0.3f * userg, -2.302e-07f, 1.995e+04f, 220.9f);

    bq_highpass(&e->amp_tight, sr, 29.88f, 0.7f);
    bq_highshelf(&e->amp_bright, sr, 3532.0f, 9.754f * (1.0f - gain));
    bq_lowshelf(&e->ts_low, sr, 154.8f, (f01(q[1]) - 0.5f) * 2.0f * 10.0f);
    bq_peak(&e->ts_mid, sr, 439.0f, 3.031f * 0.1f, (f01(q[2]) - 0.5f) * 2.0f * 8.0f + -11.81f);
    bq_highshelf(&e->ts_high, sr, 1005.0f, (f01(q[3]) - 0.5f) * 2.0f * 10.0f);
    bq_highshelf(&e->amp_pres, sr, 2825.0f, f01(q[4]) * 7.0f - 1.0f);
    bq_lowshelf(&e->amp_res, sr, 93.49f, 1.404f);
    bq_peak(&e->amp_voice, sr, 599.8f, 0.8f, -7.461f);
    e->amp_sagk = 4.05f * 0.012f;
    e->amp_envk = 1.0f - eb_expf(-1.0f / (0.1f * sr));
    e->amp_bk = 0.35f * e->amp_envk;
    e->amp_pw = 35.8f * 0.1f;
    e->amp_pwn = 1.0f / px_tanh(e->amp_pw);
    {
        float gi = gain * 10.0f;
        int i0 = (int)gi;
        if (i0 > 9) i0 = 9;
        volatile float levels[11];
        levels[0] = 33.46f;
        levels[1] = 33.33f;
        levels[2] = 31.97f;
        levels[3] = 30.00f;
        levels[4] = 27.92f;
        levels[5] = 26.05f;
        levels[6] = 24.35f;
        levels[7] = 22.90f;
        levels[8] = 21.59f;
        levels[9] = 20.46f;
        levels[10] = 19.48f;
        float db = levels[i0] + (levels[i0 + 1] - levels[i0]) * (gi - i0);
        e->amp_out = db2lin(db - 20.f); // COMPUTE nominal input is -18 dBFS RMS.
    }
}
