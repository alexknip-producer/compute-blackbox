// SPDX-License-Identifier: GPL-3.0-only
#include "mode.h"

#define MODE(rate, n) {rate, n, SLOTS * n, sizeof(int32_t) * SLOTS * n, 24000000u * (n) / (rate)}
const AudioMode modes[MODE_COUNT] = {
    MODE(44100, 64), MODE(44100, 32), MODE(44100, 16),
    MODE(48000, 64), MODE(48000, 32), MODE(48000, 16),
#if COMPUTE_ADAPTIVE
    MODE(48000, 8), MODE(48000, 128),
#endif
};

int select_mode_limit(const Workload *work, unsigned percent)
{
    int best = -1;
    for (int i = 0; i < MODE_COUNT; ++i) {
        unsigned worst = work->worst_ticks[i], window = work->shortest_ticks[i];
        if (!(work->compatible & (1u << i)) || !worst || !window) continue;
        // Use the smaller of nominal and observed ownership periods.
        if (window > modes[i].period_ticks) window = modes[i].period_ticks;
        if (worst > window * percent / 100) continue;
        if (best < 0 || modes[i].frames < modes[best].frames ||
            (modes[i].frames == modes[best].frames &&
             modes[i].rate > modes[best].rate))
            best = i;
    }
    return best;
}

int select_mode(const Workload *work)
{
    return select_mode_limit(work, 70);
}
