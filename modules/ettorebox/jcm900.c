// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#define STAGES 3
#include "amp.h"

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float gain = f01(q[0]);
    float userg = 0.3f + gain * gain * 3.2f;

    valve(e, 0, 2.21f * userg, 0.04791f, 2.094e+04f, 145.2f);

    valve(e, 1, 3.039f * userg, 0.3043f, 2.089e+04f, 170.2f);

    valve(e, 2, 2.231f * userg, -0.1265f, 2.085e+04f, 173.3f);

    bq_highpass(&e->amp_tight, sr, 53.37f, 0.7f);
    bq_highshelf(&e->amp_bright, sr, 4123.0f, 12.42f * (1.0f - gain));
    bq_lowshelf(&e->ts_low, sr, 50.09f, (f01(q[1]) - 0.5f) * 2.0f * 11.0f);
    bq_peak(&e->ts_mid, sr, 567.8f, 2.264f * 0.1f, (f01(q[2]) - 0.5f) * 2.0f * 10.0f + -16.09f);
    bq_highshelf(&e->ts_high, sr, 833.8f, (f01(q[3]) - 0.5f) * 2.0f * 10.0f);
    bq_highshelf(&e->amp_pres, sr, 9891.0f, f01(q[4]) * 7.0f - 1.0f);
    bq_lowshelf(&e->amp_res, sr, 107.4f, 3.579f);
    bq_peak(&e->amp_voice, sr, 2480.0f, 0.8f, 2.732f);
    e->amp_sagk = 16.73f * 0.012f;
    e->amp_envk = 1.0f - eb_expf(-1.0f / (0.1f * sr));
    e->amp_bk = 0.35f * e->amp_envk;
    e->amp_pw = 50.37f * 0.1f;
    e->amp_pwn = 1.0f / px_tanh(e->amp_pw);
    {
        float gi = gain * 10.0f;
        int i0 = (int)gi;
        if (i0 > 9) i0 = 9;
        volatile float levels[11];
        levels[0] = 24.16f;
        levels[1] = 22.28f;
        levels[2] = 16.42f;
        levels[3] = 8.88f;
        levels[4] = 1.38f;
        levels[5] = -5.30f;
        levels[6] = -10.32f;
        levels[7] = -13.23f;
        levels[8] = -14.45f;
        levels[9] = -14.83f;
        levels[10] = -14.73f;
        float db = levels[i0] + (levels[i0 + 1] - levels[i0]) * (gi - i0);
        e->amp_out = db2lin(db);
    }
}
