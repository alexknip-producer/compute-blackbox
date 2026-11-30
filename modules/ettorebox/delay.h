// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"
#include "../digital-delay/side.h"

// Two seconds at 24 kHz, plus the maximum tape modulation excursion.
enum { DELAY_TICKS = 48500 };
typedef struct {
    int16_t dly_buf[DELAY_TICKS];
    int dly_w;
    int dly_heads;
    int dly_tick;
    float dly_xa;
    float dly_y1;
    float dly_dp;
    float dly_len;
    float dly_tgt;
    float dly_fb;
    float dly_mix;
    float dly_ph;
    float dly_ph2;
    float dly_inc;
    float dly_inc2;
    float dly_wow;
    float dly_flut;
    float dly_mod;
    float dly_sat;
    float dly_satn;
    float dly_q;
    float dly_hn;
    float dly_hf;
    float dly_env;
    px_bq dly_lp;
    px_bq dly_hp;
    DelaySide side;
    unsigned valid;
    uint8_t initialized, last[CONTROL_COUNT];
} px_engine;

INLINE float dly_ms(int v) { return v <= 80 ? 20.0f + (float)v * 12.25f : 1000.0f + (float)(v - 80) * 50.0f; }

INLINE float dly_read(const int16_t *buf, int i, float f)
{
    int a = i - 1, b = i + 1, c = i + 2;
    if (a < 0) a += DELAY_TICKS;
    if (b >= DELAY_TICKS) b -= DELAY_TICKS;
    if (c >= DELAY_TICKS) c -= DELAY_TICKS;
    return hermite((float)buf[a], (float)buf[i], (float)buf[b], (float)buf[c], f) * (1.0f / 16384.0f);
}

INLINE float dly_tap(const px_engine *e, float d)
{
    int di = (int)d;
    float f = d - (float)di;
    int i = e->dly_w - di - 1;
    if (i < 0) i += DELAY_TICKS;
    int history = (int)e->valid - di;
    if (history >= 2) return dly_read(e->dly_buf, i, 1.f - f);
    if (history < -1) return 0.f;
    int b = i + 1, c = i + 2;
    if (b >= DELAY_TICKS) b -= DELAY_TICKS;
    if (c >= DELAY_TICKS) c -= DELAY_TICKS;
    return hermite(0.f, history >= 1 ? e->dly_buf[i] : 0.f, history >= 0 ? e->dly_buf[b] : 0.f, e->dly_buf[c],
                   1.f - f) *
           (1.f / 16384.f);
}

enum { SINGLE_HEAD, SPACE_HEADS, DUAL_HEAD };

INLINE float space_heads(const px_engine *e, float distance, float lag)
{
    float sum = 0.f;
    if (e->dly_heads & 1) sum += dly_tap(e, distance * .33333f - lag);
    if (e->dly_heads & 2) sum += dly_tap(e, distance * .66667f - lag);
    if (e->dly_heads & 4) sum += dly_tap(e, distance - lag);
    return sum;
}

INLINE float quantize_repeat(float sample, float scale)
{
    float v = sample * scale;
    return (float)(int)(v + (v >= 0.f ? .5f : -.5f)) / scale;
}

// The CPU1 return is two worker blocks behind. Advance only the audible head;
// the recirculating tap retains the physical round-trip time.
INLINE float delay_sample(px_engine *e, float x, int heads, int modulation, int flutter, int crush,
                          int saturate)
{
    if (!e->dly_tick) {
        e->dly_xa = x;
        e->dly_tick = 1;
        return e->dly_y1 * e->dly_mix;
    }
    x = .5f * (e->dly_xa + x);
    e->dly_len += (e->dly_tgt - e->dly_len) * .0008f;
    float rd = e->dly_len;
    if (modulation) {
        e->dly_ph = wrap1(e->dly_ph + e->dly_inc);
        rd += (e->dly_wow + e->dly_mod) * (1.f + lfo_sin(e->dly_ph));
        if (flutter) {
            e->dly_ph2 = wrap1(e->dly_ph2 + e->dly_inc2);
            rd += e->dly_flut * (1.f + lfo_sin(e->dly_ph2));
        }
    }
    const float lag = LLFX_WET_FRAMES;
    float feedback, wet;
    if (heads == SPACE_HEADS) {
        feedback = space_heads(e, rd, 0.f) * e->dly_hf;
        wet = space_heads(e, rd, lag) * e->dly_hn;
    } else {
        feedback = dly_tap(e, rd);
        wet = dly_tap(e, rd - lag);
        if (heads == DUAL_HEAD) wet = .6f * (wet + .8f * dly_tap(e, .75f * rd - lag));
    }
    if (crush) {
        wet = quantize_repeat(wet, e->dly_q);
        feedback = quantize_repeat(feedback, e->dly_q);
    }
    feedback = bq_run(&e->dly_hp, bq_run(&e->dly_lp, feedback)) * e->dly_fb;
    if (saturate) feedback = px_tanh(feedback * e->dly_sat) * e->dly_satn;
    float write = x + feedback, peak = px_abs(write);
    e->dly_env = peak > e->dly_env ? peak : e->dly_env * .9999f;
    e->dly_buf[e->dly_w] = dl_q(write, e->dly_env < 2.e-4f ? 0.f : .5f);
    if (e->valid < DELAY_TICKS) ++e->valid;
    if (++e->dly_w == DELAY_TICKS) e->dly_w = 0;

    float shaped = 1.15f * wet - .15f * e->dly_dp;
    e->dly_dp = wet;
    float output = .5f * (e->dly_y1 + shaped) * e->dly_mix;
    e->dly_y1 = shaped;
    e->dly_tick = 0;
    return output;
}
