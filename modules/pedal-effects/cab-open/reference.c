// SPDX-License-Identifier: GPL-3.0-or-later
// Host-only adapter; compile with -I /path/to/openpocket/engine.
#include "px_dsp.c"

static cab_set cab;
static float history[64], modes[PX_CABM][2], trim;
static int cursor;

float reference_set(int model, int body, int bright, int mic)
{
    px_preset_t p = {0};
    p.type[PX_B_CAB] = model;
    uint8_t *q = p.p[PX_B_CAB];
    q[0] = body; q[1] = bright; q[2] = mic;
    cab_make(48000.f, &p, &cab);
    trim = db2lin(CAB_DB[model]);
    memset(history, 0, sizeof history);
    memset(modes, 0, sizeof modes);
    cursor = 0;
    return cab.g * cab.cd.dg * trim;
}

const float *reference_mode(int m) { return cab.cd.m[m]; }

void reference_run(float *pcm, int n)
{
    for (int j = 0; j < n; ++j) {
        float x = pcm[j];
        for (int i = 0; i < cab.n; ++i) x = bq_run(&cab.f[i], x);
        pcm[j] = cab_detail(&cab.cd, x, history, &cursor, modes) * cab.g * trim;
    }
}

void reference_shape(int model, float out[12])
{
    const cab_v *v = &CV[model];
    const float hz[3] = {v->bump, v->p1, v->p2};
    const float db[3] = {v->bump_db, v->p1db, v->p2db};
    const float q[3] = {1.f, 1.4f, 1.6f};
    for (int i=0; i<3; ++i) {
        float w = 2.f*PI_F*hz[i]/48000.f;
        out[i*3] = -2.f*cosf(w);
        out[i*3+1] = sinf(w)/(2.f*q[i]);
        out[i*3+2] = powf(10.f,db[i]/40.f);
    }
    out[9] = v->lp;
    out[10] = v->lpq > 0.f ? v->lpq : .9f;
    out[11] = (float)cab.n;
}

void reference_section(int i, float out[5])
{
    const px_bq *q = &cab.f[i];
    out[0]=q->b0; out[1]=q->b1; out[2]=q->b2; out[3]=q->a1; out[4]=q->a2;
}
