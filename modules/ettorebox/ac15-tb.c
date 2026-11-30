// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#define STAGES 3
#include "amp.h"

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float gain = f01(q[0]);
    float userg = 0.3f + gain * gain * 3.2f;

    valve(e, 0, 9.42f * userg, 0.06444f, 2544.0f, 67.75f);

    valve(e, 1, 9.975f * userg, -0.4316f, 4256.0f, 71.05f);

    valve(e, 2, 1.816f * userg, 3.31e-07f, 5172.0f, 114.9f);

    bq_highpass(&e->amp_tight, sr, 92.86f, 0.7f);
    bq_highshelf(&e->amp_bright, sr, 1343.0f, 19.65f * (1.0f - gain));
    bq_lowshelf(&e->ts_low, sr, 77.92f, (f01(q[1]) - 0.5f) * 2.0f * 9.0f);
    bq_peak(&e->ts_mid, sr, 878.4f, 7.153f * 0.1f, (f01(q[2]) - 0.5f) * 2.0f * 8.0f + -10.72f);
    bq_highshelf(&e->ts_high, sr, 703.2f, (f01(q[3]) - 0.5f) * 2.0f * 11.0f);
    bq_highshelf(&e->amp_pres, sr, 1731.0f, f01(q[4]) * 7.0f - 1.0f);
    bq_lowshelf(&e->amp_res, sr, 40.08f, 0.8217f);
    bq_peak(&e->amp_voice, sr, 4552.0f, 0.8f, 12.52f);
    e->amp_sagk = 196.4f * 0.012f;
    e->amp_envk = 1.0f - eb_expf(-1.0f / (0.1f * sr));
    e->amp_bk = 0.35f * e->amp_envk;
    e->amp_pw = 6.342f * 0.1f;
    e->amp_pwn = 1.0f / px_tanh(e->amp_pw);
    {
        float gi = gain * 10.0f;
        int i0 = (int)gi;
        if (i0 > 9) i0 = 9;
        volatile float levels[11];
        levels[0] = 1.77f;
        levels[1] = 0.87f;
        levels[2] = -2.79f;
        levels[3] = -6.71f;
        levels[4] = -9.39f;
        levels[5] = -10.38f;
        levels[6] = -10.51f;
        levels[7] = -10.45f;
        levels[8] = -10.24f;
        levels[9] = -9.92f;
        levels[10] = -9.52f;
        float db = levels[i0] + (levels[i0 + 1] - levels[i0]) * (gi - i0);
        e->amp_out = db2lin(db);
    }
}
