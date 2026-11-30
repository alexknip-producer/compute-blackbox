// SPDX-License-Identifier: GPL-3.0-or-later
// EttoreBox mono_yin. Freeze the two ring cursors for each estimate and
// evaluate one lag per sample. Both stages see one consistent analysis window.
INLINE void tracker_step(px_engine *e)
{
    unsigned phase = (unsigned)e->syn_w & 127;
    if (!phase) {
        e->anchor = e->syn_w;
        e->dec_anchor = e->px_mt_dw;
        e->cumulative = 0.f;
        e->fine_count = 0;
        e->tracking = 1;
    }
    if (!e->tracking) return;
    float *d = e->px_mt_d;
    if (phase < 93) {
        int lag = phase + 1;
        const float *dr = e->syn_buf + 2048;
        float sum = 0.f;
        for (int j = 0; j < 64; ++j) {
            float delta = dr[(e->dec_anchor - 1 - j) & 255] - dr[(e->dec_anchor - 1 - j - lag) & 255];
            sum += delta * delta;
        }
        e->cumulative += sum;
        d[lag] = e->cumulative > 1.e-20f ? sum * lag / e->cumulative : 1.f;
        return;
    }
    if (phase == 93) {
        int tau = 4, minimum = 4;
        for (int t = 5; t <= 92; ++t)
            if (d[t] < d[minimum]) minimum = t;
        if (d[minimum] > .45f) {
            e->tracking = 0;
            mono_est(e, 0.f, 1.f);
            return;
        }
        while (d[tau] >= d[minimum] + .15f)
            ++tau;
        while (tau < 92 && d[tau + 1] < d[tau])
            ++tau;
        float a = d[tau - 1], b = d[tau], c = d[tau + 1], den = a - 2.f * b + c;
        e->period8 = tau + (den > 1.e-9f ? .5f * (a - c) / den : 0.f);
        e->clarity = d[tau];
        int period = (int)(e->period8 * 8.f + .5f);
        int lo = period - 10 < 24 ? 24 : period - 10;
        e->fine_start = lo - 1;
        e->fine_count = period + 12 - e->fine_start;
        e->fine_best = 1;
    }
    int i = (int)phase - 93;
    int lag = e->fine_start + i;
    float sum = 0.f;
    for (int j = 0; j < 256; j += 2) {
        float delta = e->syn_buf[(e->anchor - 1 - j) & 2047] - e->syn_buf[(e->anchor - 1 - j - lag) & 2047];
        sum += delta * delta;
    }
    e->px_mt_df[i] = sum;
    if (i > 1 && i < e->fine_count - 1 && sum < e->px_mt_df[e->fine_best]) e->fine_best = i;
    if (i + 1 < e->fine_count) return;
    int best = e->fine_best;
    float period = e->period8 * 8.f;
    if (best > 1 && best < e->fine_count - 2) {
        float a = e->px_mt_df[best - 1], b = e->px_mt_df[best], c = e->px_mt_df[best + 1],
              den = a - 2.f * b + c;
        period = e->fine_start + best + (den > 1.e-12f ? .5f * (a - c) / den : 0.f);
    }
    e->tracking = 0;
    mono_est(e, 48000.f / period, e->clarity);
}
