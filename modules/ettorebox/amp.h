// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "volume.h"
#include "dsp.h"

typedef struct {
    px_hb os_a[4];
    float amp_g[STAGES];
    float amp_bias[STAGES];
    float amp_boff[STAGES];
    float amp_env[STAGES];
    float amp_envk;
    float amp_bk;
    px_bq amp_tight;
    px_bq amp_bright;
    px_op amp_hp[STAGES];
    px_op amp_lp[STAGES];
    px_bq ts_low;
    px_bq ts_mid;
    px_bq ts_high;
    px_bq amp_pres;
    px_bq amp_res;
    px_bq amp_voice;
    float amp_sag;
    float amp_sagk;
    float amp_pw;
    float amp_pwn;
    float amp_out;
    float sag_pa;
    float sag_pre;
    uint8_t initialized, last[5];
    LlfxVolume volume;
} px_engine;

#include "halfband.h"
INLINE float triode(float u)
{
    float u2 = u * u;
    if (u >= 0.0f) return u > 2.1f ? 0.7f : u * (13.23f + u2) / (13.23f + 9.0f * u2);
    return u < -3.0f ? -1.0f : u * (27.0f + u2) / (27.0f + 9.0f * u2);
}

INLINE float amp_stage(px_engine *e, int i, float x, int upd)
{
    x = op_run(&e->amp_hp[i], x);
    float u = x * e->amp_g[i] + e->amp_bias[i] - e->amp_env[i];
    if (upd) e->amp_env[i] += (u > 0.0f ? u : 0.0f) * e->amp_bk - e->amp_env[i] * e->amp_envk;
    x = triode(u) - e->amp_boff[i] + 0.f;
    return op_run(&e->amp_lp[i], x);
}

INLINE void configure(px_engine *e, const uint8_t *q);
INLINE void valve(px_engine *e, int i, float gain, float bias, float lp, float hp)
{
    e->amp_g[i] = gain;
    e->amp_bias[i] = bias;
    e->amp_boff[i] = triode(bias);
    op_lp(&e->amp_lp[i], 192000.f, lp * .85f);
    op_hp(&e->amp_hp[i], 192000.f, hp);
}
INLINE float process_sample(px_engine *e, float x, float *side)
{

    float u[4];
    x = bq_run(&e->amp_bright, bq_run(&e->amp_tight, x)) * e->sag_pre;
    up4(e->os_a, x, u);
    for (int j = 0; j < 4; ++j) {
        for (int i = 0; i < STAGES; ++i)
            u[j] = amp_stage(e, i, u[j], j == 0);
    }
    x = down4(e->os_a, u);
    x = bq_run(&e->ts_low, x);
    x = bq_run(&e->ts_mid, x);
    x = bq_run(&e->ts_high, x);
    x = bq_run(&e->amp_voice, x);
    x = bq_run(&e->amp_res, x);
    x = bq_run(&e->amp_pres, x);
    float a = px_abs(x);
    e->amp_sag += (a - e->amp_sag) * 0.002f;
    x = px_tanh(x * e->amp_pw) * e->amp_pwn * e->sag_pa;
    x = x * e->amp_out + 0.f;

    return x;
}

#define OUTPUT_VOLUME 5
#define CONTROL_COUNT 5
#define OUTPUT_GAIN 1.0000000000f
INLINE void before_block(px_engine *e, const uint8_t *q)
{
    e->sag_pa = 1.f / (1.f + e->amp_sag * e->amp_sagk);
    e->sag_pre = 1.f / (1.f + e->amp_sag * e->amp_sagk * .3f);
}
#define BEFORE_BLOCK before_block
#include "process.h"
