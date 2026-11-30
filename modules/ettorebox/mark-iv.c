// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#define STAGES 4
#include "amp.h"

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float gain = f01(q[0]);
    float userg = 0.3f + gain * gain * 3.2f;

    valve(e, 0, 7.683f * userg, 0.01532f, 1.105e+04f, 37.8f);

    valve(e, 1, 7.948f * userg, -0.01585f, 1.025e+04f, 61.58f);

    valve(e, 2, 8.82f * userg, 0.0974f, 9167.0f, 79.03f);

    valve(e, 3, 6.955f * userg, -0.1513f, 7818.0f, 53.29f);

    bq_highpass(&e->amp_tight, sr, 121.7f, 0.7f);
    bq_highshelf(&e->amp_bright, sr, 1317.0f, 7.075f * (1.0f - gain));
    bq_lowshelf(&e->ts_low, sr, 410.8f, (f01(q[1]) - 0.5f) * 2.0f * 12.0f);
    bq_peak(&e->ts_mid, sr, 588.3f, 4.153f * 0.1f, (f01(q[2]) - 0.5f) * 2.0f * 12.0f + -14.18f);
    bq_highshelf(&e->ts_high, sr, 708.6f, (f01(q[3]) - 0.5f) * 2.0f * 10.0f);
    bq_highshelf(&e->amp_pres, sr, 1864.0f, f01(q[4]) * 7.0f - 1.0f);
    bq_lowshelf(&e->amp_res, sr, 107.2f, 0.7193f);
    bq_peak(&e->amp_voice, sr, 300.3f, 0.8f, -0.1191f);
    e->amp_sagk = 30.97f * 0.012f;
    e->amp_envk = 1.0f - eb_expf(-1.0f / (0.1f * sr));
    e->amp_bk = 0.45f * e->amp_envk;
    e->amp_pw = 15.42f * 0.1f;
    e->amp_pwn = 1.0f / px_tanh(e->amp_pw);
    {
        float gi = gain * 10.0f;
        int i0 = (int)gi;
        if (i0 > 9) i0 = 9;
        volatile float levels[11];
        levels[0] = -9.89f;
        levels[1] = -11.42f;
        levels[2] = -14.87f;
        levels[3] = -16.51f;
        levels[4] = -16.89f;
        levels[5] = -16.81f;
        levels[6] = -16.48f;
        levels[7] = -16.00f;
        levels[8] = -15.14f;
        levels[9] = -14.69f;
        levels[10] = -14.40f;
        float db = levels[i0] + (levels[i0 + 1] - levels[i0]) * (gi - i0);
        e->amp_out = db2lin(db);
    }
}
