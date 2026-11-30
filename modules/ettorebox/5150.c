// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#define STAGES 4
#include "amp.h"

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float gain = f01(q[0]);
    float userg = 0.3f + gain * gain * 3.2f;

    valve(e, 0, 7.122f * userg, 0.001611f, 8118.0f, 35.27f);

    valve(e, 1, 7.229f * userg, -0.02376f, 8207.0f, 46.39f);

    valve(e, 2, 11.68f * userg, 0.1732f, 8905.0f, 56.44f);

    valve(e, 3, 10.45f * userg, -0.0003214f, 1.582e+04f, 38.31f);

    bq_highpass(&e->amp_tight, sr, 95.85f, 0.7f);
    bq_highshelf(&e->amp_bright, sr, 1282.0f, 5.8f * (1.0f - gain));
    bq_lowshelf(&e->ts_low, sr, 494.3f, (f01(q[1]) - 0.5f) * 2.0f * 12.0f);
    bq_peak(&e->ts_mid, sr, 603.4f, 3.356f * 0.1f, (f01(q[2]) - 0.5f) * 2.0f * 11.0f + -8.117f);
    bq_highshelf(&e->ts_high, sr, 4957.0f, (f01(q[3]) - 0.5f) * 2.0f * 11.0f);
    bq_highshelf(&e->amp_pres, sr, 7287.0f, f01(q[4]) * 7.0f - 1.0f);
    bq_lowshelf(&e->amp_res, sr, 136.9f, 6.174f);
    bq_peak(&e->amp_voice, sr, 7286.0f, 0.8f, -1.026f);
    e->amp_sagk = 16.01f * 0.012f;
    e->amp_envk = 1.0f - eb_expf(-1.0f / (0.1f * sr));
    e->amp_bk = 0.45f * e->amp_envk;
    e->amp_pw = 9.421f * 0.1f;
    e->amp_pwn = 1.0f / px_tanh(e->amp_pw);
    {
        float gi = gain * 10.0f;
        int i0 = (int)gi;
        if (i0 > 9) i0 = 9;
        volatile float levels[11];
        levels[0] = -13.95f;
        levels[1] = -14.69f;
        levels[2] = -16.58f;
        levels[3] = -17.36f;
        levels[4] = -17.30f;
        levels[5] = -16.95f;
        levels[6] = -16.45f;
        levels[7] = -15.83f;
        levels[8] = -14.94f;
        levels[9] = -14.50f;
        levels[10] = -14.15f;
        float db = levels[i0] + (levels[i0 + 1] - levels[i0]) * (gi - i0);
        e->amp_out = db2lin(db);
    }
}
