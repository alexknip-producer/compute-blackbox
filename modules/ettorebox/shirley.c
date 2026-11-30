// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#define STAGES 3
#include "amp.h"

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float gain = f01(q[0]);
    float userg = 0.3f + gain * gain * 3.2f;

    valve(e, 0, 14.57f * userg, 8.291e-05f, 1.609e+04f, 75.04f);

    valve(e, 1, 12.87f * userg, 1.581e-06f, 9064.0f, 90.07f);

    valve(e, 2, 0.9559f * userg, 0.4817f, 1.022e+04f, 140.2f);

    bq_highpass(&e->amp_tight, sr, 104.2f, 0.7f);
    bq_highshelf(&e->amp_bright, sr, 735.8f, 19.94f * (1.0f - gain));
    bq_lowshelf(&e->ts_low, sr, 212.9f, (f01(q[1]) - 0.5f) * 2.0f * 11.0f);
    bq_peak(&e->ts_mid, sr, 536.8f, 3.517f * 0.1f, (f01(q[2]) - 0.5f) * 2.0f * 10.0f + -10.71f);
    bq_highshelf(&e->ts_high, sr, 3829.0f, (f01(q[3]) - 0.5f) * 2.0f * 10.0f);
    bq_highshelf(&e->amp_pres, sr, 2764.0f, f01(q[4]) * 7.0f - 1.0f);
    bq_lowshelf(&e->amp_res, sr, 159.2f, 6.964f);
    bq_peak(&e->amp_voice, sr, 1368.0f, 0.8f, 0.01628f);
    e->amp_sagk = 105.2f * 0.012f;
    e->amp_envk = 1.0f - eb_expf(-1.0f / (0.1f * sr));
    e->amp_bk = 0.35f * e->amp_envk;
    e->amp_pw = 16.02f * 0.1f;
    e->amp_pwn = 1.0f / px_tanh(e->amp_pw);
    {
        float gi = gain * 10.0f;
        int i0 = (int)gi;
        if (i0 > 9) i0 = 9;
        volatile float levels[11];
        levels[0] = 2.19f;
        levels[1] = 1.35f;
        levels[2] = -2.24f;
        levels[3] = -5.81f;
        levels[4] = -7.34f;
        levels[5] = -6.99f;
        levels[6] = -5.67f;
        levels[7] = -4.08f;
        levels[8] = -2.82f;
        levels[9] = -1.93f;
        levels[10] = -1.24f;
        float db = levels[i0] + (levels[i0 + 1] - levels[i0]) * (gi - i0);
        e->amp_out = db2lin(db);
    }
}
