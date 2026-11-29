// SPDX-License-Identifier: GPL-3.0-only
#include "raw.h"
#include "gains.inc"

void master_set(Master *m, unsigned position)
{
    if (position > 100 || m->position == position) return;
    m->position = position;
    m->clipped = 0;
    m->target = gain_table[position];
    m->increment = (m->target - m->gain) / RAMP_FRAMES;
    m->remaining = RAMP_FRAMES;
}

int master_db_tenths(unsigned position)
{
    return db_table[position <= 100 ? position : 100];
}

static int32_t pcm24(int32_t word)
{
    uint32_t bits = (uint32_t)word & 0xffffff;
    return (int32_t)(bits ^ 0x800000) - 0x800000;
}

static int32_t scale(int32_t word, Master *m)
{
    const int64_t scaled = (int64_t)pcm24(word) * m->gain;
    if (scaled > (int64_t)8388607 * GAIN_ONE) {
        m->clipped = 1;
        return 8388607;
    }
    if (scaled < (int64_t)-8388608 * GAIN_ONE) {
        m->clipped = 1;
        return -8388608;
    }
    return (int32_t)(scaled / GAIN_ONE);
}

void raw_transfer(Master *m, const int32_t *rx, int32_t *tx)
{
    if (m->remaining == 0 && m->gain == GAIN_ONE) {
        for (unsigned i = 0; i < AUDIO_WORDS; ++i) tx[i] = pcm24(rx[i]);
        return;
    }
    for (unsigned i = 0; i < AUDIO_WORDS; i += 2) {
        if (m->remaining) {
            --m->remaining;
            m->gain = m->remaining ? m->gain + m->increment : m->target;
        }
        tx[i] = scale(rx[i], m);
        tx[i + 1] = scale(rx[i + 1], m);
    }
}

void dma_callback(DmaPair *p, Master *m, Direction dir, int32_t *half, int bytes,
                  uint32_t ticks, const int32_t *active_rx, const int32_t *active_tx)
{
    if (!half || bytes != HALF_BYTES || half == (dir == RX ? active_rx : active_tx)) {
        p->pending[RX] = p->pending[TX] = 0;
        ++p->faults;
        return;
    }
    if (dir == RX) {
        if (p->previous[RX] && ticks - p->received_at > HALF_TICKS + PAIR_TICKS) ++p->faults;
        p->received_at = ticks;
    }
    if (p->previous[dir] == half) ++p->faults;
    p->previous[dir] = half;

    if (p->pending[dir] || ticks - p->since >= PAIR_TICKS) {
        if (p->pending[RX] || p->pending[TX]) ++p->faults;
        p->pending[RX] = p->pending[TX] = 0;
    }
    p->pending[dir] = half;
    int32_t *rx = p->pending[RX], *tx = p->pending[TX];
    if (rx && tx) {
        if (rx == active_rx || tx == active_tx) {
            ++p->faults;
            if (tx != active_tx)
                for (unsigned i = 0; i < AUDIO_WORDS; ++i) tx[i] = 0;
        } else {
            raw_transfer(m, rx, tx);
            ++p->transfers;
        }
        p->pending[RX] = p->pending[TX] = 0;
    } else {
        p->since = ticks;
        // A missing RX must leave silence in the free TX half.
        if (dir == TX)
            for (unsigned i = 0; i < AUDIO_WORDS; ++i) half[i] = 0;
    }
}
