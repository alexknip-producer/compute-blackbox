// SPDX-License-Identifier: GPL-3.0-only
#include "raw.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int32_t input[AUDIO_WORDS], output[AUDIO_WORDS];

static void settle(Master *m, unsigned p)
{
    master_set(m, p);
    for (unsigned i = 0; i < RAMP_FRAMES; i += AUDIO_FRAMES)
        raw_transfer(m, input, output);
    assert(m->remaining == 0);
}

static void test_curve(void)
{
    Master m = {0};
    for (unsigned i = 0; i < AUDIO_WORDS; ++i) input[i] = 1000000;
    int32_t last = -1;
    for (unsigned p = 0; p <= 100; ++p) {
        double expected = p <= 50 ? pow(p / 50.0, 2) : pow(10, (p - 50) * 0.012);
        settle(&m, p);
        assert(fabs(m.gain / (double)GAIN_ONE - expected) <= 0.50001 / GAIN_ONE);
        assert(m.gain > last);
        last = m.gain;
        assert(abs((int)(expected * 1000000) - output[AUDIO_WORDS - 1]) <= 1);
        if (p) assert(fabs(master_db_tenths(p) - 200 * log10(expected)) < 0.51);
    }
    assert(master_db_tenths(25) == -120 && master_db_tenths(50) == 0);
    assert(master_db_tenths(75) == 60 && master_db_tenths(100) == 120);

    // Both channels share each gain step. The second change interrupts a ramp.
    master_set(&m, 0);
    raw_transfer(&m, input, output);
    for (unsigned i = 2; i < AUDIO_WORDS; i += 2) {
        assert(output[i] < output[i-2] && output[i] == output[i+1]);
        assert(output[i-2] - output[i] < 32000);
    }
    int32_t before = output[AUDIO_WORDS-1];
    master_set(&m, 50);
    raw_transfer(&m, input, output);
    assert(abs(before - output[0]) < 10000);
    settle(&m, 0);
    raw_transfer(&m, input, output);
    for (unsigned i = 0; i < AUDIO_WORDS; ++i) assert(output[i] == 0);
}

static void test_clip(void)
{
    Master m = {0};
    memset(input, 0, sizeof input);
    settle(&m, 50);
    input[0] = 8388607;
    input[1] = 0x00800000; // Packed signed minimum with no sign extension.
    input[2] = (int32_t)0xff7fffffu;
    raw_transfer(&m, input, output);
    assert(output[0] == 8388607 && output[1] == -8388608 && output[2] == 8388607 && !m.clipped);
    memset(input, 0, sizeof input);
    settle(&m, 100);
    for (int x = -2100000; x <= 2100000; x += 1000) {
        input[1] = x;
        raw_transfer(&m, input, output);
        assert(output[1] == (int32_t)((int64_t)x * m.gain / GAIN_ONE));
        assert(!m.clipped);
    }
    const int safe = (int)((int64_t)8388607 * GAIN_ONE / m.gain);
    input[1] = safe;
    raw_transfer(&m, input, output);
    assert(!m.clipped);
    input[1]++;
    raw_transfer(&m, input, output);
    assert(output[1] == 8388607 && m.clipped);
    input[1] = 0;
    raw_transfer(&m, input, output);
    master_set(&m, 100);
    (void)master_db_tenths(100);
    assert(m.clipped);
    master_set(&m, 99);
    assert(!m.clipped);
    input[0] = -8388608;
    raw_transfer(&m, input, output);
    assert(output[0] == -8388608 && m.clipped);
}

static void test_dma(void)
{
    DmaPair q = {0};
    Master m = {0};
    settle(&m, 50);
    int32_t rx[2][AUDIO_WORDS] = {{0}}, tx[2][AUDIO_WORDS] = {{0}};
    uint32_t clock = UINT32_MAX - HALF_TICKS;
    for (unsigned block = 0; block < 100000; ++block, clock += HALF_TICKS) {
        unsigned k = block & 1, busy = k ^ 1;
        for (unsigned i = 0; i < AUDIO_WORDS; ++i)
            rx[k][i] = (int32_t)((block * AUDIO_WORDS + i) & 0xffffff) - 8388608;
        Direction first = block % 3 ? TX : RX;
        dma_callback(&q, &m, first, first == RX ? rx[k] : tx[k], HALF_BYTES, clock, rx[busy], tx[busy]);
        dma_callback(&q, &m, first == RX ? TX : RX, first == RX ? tx[k] : rx[k], HALF_BYTES, clock + 40, rx[busy], tx[busy]);
        assert(!memcmp(rx[k], tx[k], HALF_BYTES));
        assert(q.transfers == block + 1 && !q.faults);
        if (block) assert(!memcmp(rx[busy], tx[busy], HALF_BYTES));
    }

    dma_callback(&q, &m, TX, tx[0], HALF_BYTES, clock, rx[1], tx[1]);
    dma_callback(&q, &m, RX, rx[0], HALF_BYTES, clock + PAIR_TICKS, rx[1], tx[1]);
    assert(q.faults && q.transfers == 100000);
    for (unsigned i = 0; i < AUDIO_WORDS; ++i) assert(!tx[0][i]);
    q = (DmaPair){0};
    dma_callback(&q, &m, TX, tx[0], HALF_BYTES, clock, rx[1], tx[1]);
    tx[0][0] = 73; // DMA has since reclaimed this half.
    dma_callback(&q, &m, RX, rx[0], HALF_BYTES, clock + 1, rx[1], tx[0]);
    assert(q.faults && !q.transfers && tx[0][0] == 73);
    dma_callback(&q, &m, RX, rx[1], 12, clock + 2, rx[0], tx[0]);
    assert(!q.pending[TX] && !q.pending[RX]);
    // Change gain after the first callback; no precomputed old block can relatch.
    memset(rx, 0, sizeof rx);
    dma_callback(&q, &m, RX, rx[0], HALF_BYTES, clock + 3, rx[1], tx[1]);
    m.clipped = 1;
    master_set(&m, 25);
    dma_callback(&q, &m, TX, tx[0], HALF_BYTES, clock + 4, rx[1], tx[1]);
    assert(!m.clipped && q.transfers == 1);
}

int main(void)
{
    test_curve();
    test_clip();
    test_dma();
    puts("PASS: 101 Master positions, ramp/retarget, both PCM rails, latch, 100000 DMA64 pairs and fault injection");
}
