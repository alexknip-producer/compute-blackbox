// SPDX-License-Identifier: GPL-3.0-or-later
// DSP adapted from OpenPocket and EttoreBox, engine/px_dsp.c. See README.md.
#include "dsp.h"

typedef struct {
    float mod_buf[128];
    int mod_w;
    float mod_depth;
    px_bq mod_lp;
    float rot_h;
    float rot_d;
    float rot_hs;
    float rot_ds;
    float rot_ht;
    float rot_dt;
    float rot_hk;
    float rot_dk;
    float rot_bal;
    float last_sync_hz;
    uint8_t initialized, last[3];
} px_engine;

INLINE float mod_tap(const px_engine *e, float d)
{
    float pos = (float)e->mod_w - d;
    if (pos < 0.0f) pos += 128.0f;
    return rd_herm(e->mod_buf, 127, pos);
}

INLINE void configure(px_engine *e, const uint8_t *q)
{
    const float sr = 48000.f;
    e->rot_ht = llfx_sync_hz(q,(q[0] < 50) ? .83f : 6.7f);
    e->rot_dt = e->rot_ht * ((q[0]<50) ? (.67f/.83f) : (5.7f/6.7f));
    if (e->rot_hs <= 0.0f) {
        e->rot_hs = e->rot_ht;
        e->rot_ds = e->rot_dt;
    }
    e->rot_hk = onepole_k(sr, 1.0f);
    e->rot_dk = onepole_k(sr, 4.0f);
    e->mod_depth = f01(q[1]);
    e->rot_bal = f01(q[2]);
    bq_lowpass(&e->mod_lp, sr, 800.0f, 0.7f);
}

INLINE float process_sample(px_engine *e, float x, float *side)
{
    const float sr = 48000.f;
    e->rot_hs += (e->rot_ht - e->rot_hs) * e->rot_hk;
    e->rot_ds += (e->rot_dt - e->rot_ds) * e->rot_dk;
    e->rot_h = wrap1(e->rot_h + e->rot_hs / sr);
    e->rot_d = wrap1(e->rot_d + e->rot_ds / sr);
    float lo = bq_run(&e->mod_lp, x), hi = x - lo;
    e->mod_buf[e->mod_w] = hi;
    float hs = lfo_sin(e->rot_h);
    float horn = mod_tap(e, (0.001f + 0.00044f * e->mod_depth * hs) * sr);
    const float horn2 = mod_tap(e, (0.001f - .00044f * e->mod_depth * hs) * sr);
    if (++e->mod_w >= 128) e->mod_w = 0;
    float hc = lfo_sin(wrap1(e->rot_h + 0.25f));
    horn *= 1.0f - 0.35f * e->mod_depth * (0.5f + 0.5f * hc);

    *side =
        0.5f * ((horn - horn2 * (1.0f - 0.35f * e->mod_depth * (0.5f - 0.5f * hc))) * (0.5f + e->rot_bal) -
                lo * 0.25f * e->mod_depth * lfo_sin(e->rot_d) * (1.5f - e->rot_bal));
    lo *= 1.0f - 0.25f * e->mod_depth * (0.5f + 0.5f * lfo_sin(e->rot_d));
    x = lo * (1.5f - e->rot_bal) + horn * (0.5f + e->rot_bal);
    return x;
}

#define CONTROL_COUNT 3
#define OUTPUT_GAIN 0.9495109992f
#include "process.h"
