// SPDX-License-Identifier: GPL-3.0-or-later
// EttoreBox ps_align / ox_align. Spread normalized correlation over the life
// of the outgoing grain. A DMA callback never searches a whole grain window.
typedef struct {
    int reference, candidate, scan, limit, step, best, pending;
    float best_score;
#if FIRST_PEAK
    float score[SEARCH_OFFSET / 8 + 1];
#endif
} GrainSearch;

INLINE float aligned_voice(GrainSearch *s, const float *buf, int w, float *phase, float *offset, float inc,
                           float width)
{
    float old = *phase;
    float a = wrap1(old + inc), b = wrap1(a + .5f);
    *phase = a;
    if ((old < .5f) != (a < .5f)) {
        int head = px_abs(old - a) > .5f ? 0 : 1;
        if (s->pending && !s->step) offset[head] = s->best;
        s->pending = s->step = 0;
    }
    float half = a >= .5f ? a - .5f : a;
    float left = inc > 0.f ? .5f - half : half;
    if (!s->pending && inc && left <= (SEARCH_OFFSET / 8 + 20) * px_abs(inc)) {
        int head = inc > 0.f ? a < .5f : a >= .5f;
        // For a descending phase both heads read older samples even at restart.
        // For an ascending phase the new head needs the newest input. Freeze
        // both correlation anchors together so the entire window is available.
        int anchor = w + (inc < 0.f ? (int)(left / -inc) + 1 : 0);
        s->reference = anchor - (int)(3.f + .5f * width + offset[1 - head]);
        s->candidate = anchor - (int)(3.f + (inc < 0.f ? width : 0.f));
        s->scan = s->best = 0;
        s->step = 8;
        s->limit = SEARCH_OFFSET;
        s->best_score = -1.e30f;
        s->pending = 1;
    }
    if (s->step) {
        int stride = s->step == 8 ? 4 : 2;
        float dot = 0.f, energy = 1.e-9f;
        for (int j = 0; j < SEARCH_WINDOW; j += stride) {
            float x = buf[(s->reference - j) & 2047];
            float y = buf[(s->candidate - s->scan - j) & 2047];
            dot += x * y;
            energy += y * y;
        }
        // The signed square preserves the order of normalized correlations.
        float score = dot * px_abs(dot) / energy;
#if FIRST_PEAK
        if (s->step == 8) s->score[s->scan / 8] = score;
#endif
        if (score > s->best_score) {
            s->best = s->scan;
            s->best_score = score;
        }
        s->scan += s->step;
        if (s->scan > s->limit) {
            if (s->step == 1)
                s->step = 0;
            else {
#if FIRST_PEAK
                for (int k = 0; k * 8 < s->best && s->best_score > 0; ++k) {
                    if (s->score[k] < .81f * s->best_score) continue;
                    while (k < SEARCH_OFFSET / 8 && s->score[k + 1] >= s->score[k])
                        ++k;
                    s->best = k * 8;
                    break;
                }
#endif
                s->step = 1;
                s->scan = s->best > 7 ? s->best - 7 : 0;
                s->limit = s->best + 7;
                s->best_score = -1.e30f;
            }
        }
    }
    float pa = w - (3.f + a * width + offset[0]), pb = w - (3.f + b * width + offset[1]);
    if (pa < 0.f) pa += 2048.f;
    if (pb < 0.f) pb += 2048.f;
    float sine = lfo_sin(.5f * a), gain = sine * sine;
    return rd_frac(buf, 2047, pa) * gain + rd_frac(buf, 2047, pb) * (1.f - gain);
}
