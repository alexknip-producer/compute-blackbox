// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#define STAGES 4
#include "amp.h"

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    float gain = f01(q[0]);
    float userg = 0.3f + gain * gain * 3.2f;

    valve(e, 0, 6.752f * userg, -0.0004333f, 1.162e+04f, 25.21f);

    valve(e, 1, 4.731f * userg, -0.0001043f, 1.497e+04f, 34.53f);

    valve(e, 2, 19.9f * userg, 0.5f, 6022.0f, 172.3f);

    valve(e, 3, 0.963f * userg, 4.907e-08f, 8590.0f, 8.071f);

    bq_highpass(&e->amp_tight, sr, 83.83f, 0.7f);
    bq_highshelf(&e->amp_bright, sr, 581.3f, 17.36f * (1.0f - gain));
    bq_lowshelf(&e->ts_low, sr, 483.1f, (f01(q[1]) - 0.5f) * 2.0f * 12.0f);
    bq_peak(&e->ts_mid, sr, 631.1f, 15.95f * 0.1f, (f01(q[2]) - 0.5f) * 2.0f * 10.0f + -6.407f);
    bq_highshelf(&e->ts_high, sr, 1633.0f, (f01(q[3]) - 0.5f) * 2.0f * 10.0f);
    bq_highshelf(&e->amp_pres, sr, 1859.0f, f01(q[4]) * 7.0f - 1.0f);
    bq_lowshelf(&e->amp_res, sr, 92.49f, 12.0f);
    bq_peak(&e->amp_voice, sr, 6408.0f, 0.8f, 5.301f);
    e->amp_sagk = 39.48f * 0.012f;
    e->amp_envk = 1.0f - eb_expf(-1.0f / (0.1f * sr));
    e->amp_bk = 0.45f * e->amp_envk;
    e->amp_pw = 13.34f * 0.1f;
    e->amp_pwn = 1.0f / px_tanh(e->amp_pw);
    {
        float gi = gain * 10.0f;
        int i0 = (int)gi;
        if (i0 > 9) i0 = 9;
        volatile float levels[11];
        levels[0] = -5.03f;
        levels[1] = -6.41f;
        levels[2] = -11.05f;
        levels[3] = -14.68f;
        levels[4] = -15.95f;
        levels[5] = -15.93f;
        levels[6] = -15.34f;
        levels[7] = -14.52f;
        levels[8] = -13.48f;
        levels[9] = -12.10f;
        levels[10] = -11.04f;
        float db = levels[i0] + (levels[i0 + 1] - levels[i0]) * (gi - i0);
        e->amp_out = db2lin(db);
    }
}
