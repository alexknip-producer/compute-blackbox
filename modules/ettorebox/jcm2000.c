// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#define STAGES 4
#include "amp.h"

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float gain = f01(q[0]);
    float userg = 0.3f + gain * gain * 3.2f;

    valve(e, 0, 8.543f * userg, -0.0004265f, 1.051e+04f, 38.3f);

    valve(e, 1, 6.047f * userg, -0.04477f, 1.011e+04f, 48.77f);

    valve(e, 2, 7.104f * userg, 0.258f, 1.077e+04f, 90.03f);

    valve(e, 3, 3.937f * userg, 0.3669f, 1.818e+04f, 27.44f);

    bq_highpass(&e->amp_tight, sr, 111.2f, 0.7f);
    bq_highshelf(&e->amp_bright, sr, 1016.0f, 12.16f * (1.0f - gain));
    bq_lowshelf(&e->ts_low, sr, 51.54f, (f01(q[1]) - 0.5f) * 2.0f * 12.0f);
    bq_peak(&e->ts_mid, sr, 719.6f, 8.087f * 0.1f, (f01(q[2]) - 0.5f) * 2.0f * 10.0f + -2.586f);
    bq_highshelf(&e->ts_high, sr, 6428.0f, (f01(q[3]) - 0.5f) * 2.0f * 10.0f);
    bq_highshelf(&e->amp_pres, sr, 2911.0f, f01(q[4]) * 7.0f - 1.0f);
    bq_lowshelf(&e->amp_res, sr, 105.3f, 3.054f);
    bq_peak(&e->amp_voice, sr, 304.5f, 0.8f, 0.09714f);
    e->amp_sagk = 18.58f * 0.012f;
    e->amp_envk = 1.0f - eb_expf(-1.0f / (0.1f * sr));
    e->amp_bk = 0.45f * e->amp_envk;
    e->amp_pw = 6.411f * 0.1f;
    e->amp_pwn = 1.0f / px_tanh(e->amp_pw);
    {
        float gi = gain * 10.0f;
        int i0 = (int)gi;
        if (i0 > 9) i0 = 9;
        volatile float levels[11];
        levels[0] = -6.01f;
        levels[1] = -8.02f;
        levels[2] = -13.41f;
        levels[3] = -16.74f;
        levels[4] = -17.64f;
        levels[5] = -17.60f;
        levels[6] = -17.23f;
        levels[7] = -16.75f;
        levels[8] = -16.16f;
        levels[9] = -15.28f;
        levels[10] = -14.58f;
        float db = levels[i0] + (levels[i0 + 1] - levels[i0]) * (gi - i0);
        e->amp_out = db2lin(db);
    }
}
