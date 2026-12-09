// SPDX-License-Identifier: GPL-3.0-only
#include "raw.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const AudioMode *mode;
static int32_t input[MAX_FRAMES * SLOTS], output[MAX_FRAMES * SLOTS];

static void settle(Master *m, unsigned p)
{
    master_set(m, p);
    for (unsigned i = 0; i < RAMP_FRAMES; i += mode->frames)
        raw_transfer(m, input, output, mode->words);
    assert(m->remaining == 0);
}

static void test_curve(void)
{
    Master m = {0};
    for (unsigned i = 0; i < mode->words; ++i) input[i] = 1000000;
    for (unsigned range=0;range<MASTER_RANGE_COUNT;++range) {
        master_range=range;
        int32_t last=-1;
        double maximum=pow(10, ((int)range-MASTER_RANGE_UNITY)*0.3);
        for (unsigned p=0;p<=100;++p) {
            double expected=pow(p / 100.0,2)*maximum;
            settle(&m,p);
            assert(fabs(m.gain/(double)GAIN_ONE-expected) < 0.58 / GAIN_ONE);
            assert(m.gain>last);
            last=m.gain;
            assert(abs((int)(expected*1000000)-output[mode->words-1])<=1);
            if (p) assert(fabs(master_db_tenths(p)-200*log10(expected))<0.51);
        }
    }

    // A changed range at the same knob position starts a shared stereo ramp.
    int32_t previous=m.gain;
    master_range=MASTER_RANGE_UNITY;
    master_ramp(&m,m.position);
    assert(m.gain==previous && m.target==GAIN_ONE && m.remaining==RAMP_FRAMES);
    for (unsigned i=0;i<RAMP_FRAMES;++i) {
        raw_transfer(&m,input,output,2);
        assert(output[0]==output[1] && m.gain<previous);
        assert(previous-m.gain<(4*GAIN_ONE)/RAMP_FRAMES);
        previous=m.gain;
    }
    assert(m.gain==GAIN_ONE);

    // Both channels share each gain step. The second change interrupts a ramp.
    master_set(&m, 0);
    raw_transfer(&m, input, output, mode->words);
    for (unsigned i = 2; i < mode->words; i += 2) {
        assert(output[i] < output[i-2] && output[i] == output[i+1]);
        assert(output[i-2] - output[i] < 32000);
    }
    int32_t before = output[mode->words-1];
    master_set(&m, 50);
    raw_transfer(&m, input, output, mode->words);
    assert(abs(before - output[0]) < 32000);
    settle(&m, 0);
    raw_transfer(&m, input, output, mode->words);
    for (unsigned i = 0; i < mode->words; ++i) assert(output[i] == 0);
}

static void test_graph_headroom(void)
{
    const int32_t hot[] = {2 * 8388608 + 4, -2 * 8388608 - 4};
    int32_t out[2];
    Master master = {.gain = GAIN_ONE / 4};
    memcpy(out, hot, sizeof out);
    graph_transfer(&master, out, 2);
    assert(out[0] == 4194305 && out[1] == -4194305 && !master.clipped);
    master.gain = GAIN_ONE;
    memcpy(out, hot, sizeof out);
    graph_transfer(&master, out, 2);
    assert(out[0] == 8388607 && out[1] == -8388608 && master.clipped);
}

static void test_clip(void)
{
    Master m = {0};
    memset(input, 0, sizeof input);
    settle(&m, 100);
    input[0] = 8388607;
    input[1] = 0x00800000; // Packed signed minimum with no sign extension.
    input[2] = (int32_t)0xff7fffffu;
    raw_transfer(&m, input, output, mode->words);
    assert(output[0] == 8388607 && output[1] == -8388608 && output[2] == 8388607 && !m.clipped);
    memset(input, 0, sizeof input);
    master_range=4;
    master_ramp(&m,100);
    settle(&m, 100);
    for (int x = -2100000; x <= 2100000; x += 1000) {
        input[1] = x;
        raw_transfer(&m, input, output, mode->words);
        assert(output[1] == (int32_t)((int64_t)x * m.gain / GAIN_ONE));
        assert(!m.clipped);
    }
    const int safe = (int)((int64_t)8388607 * GAIN_ONE / m.gain);
    input[1] = safe;
    raw_transfer(&m, input, output, mode->words);
    assert(!m.clipped);
    input[1]++;
    raw_transfer(&m, input, output, mode->words);
    assert(output[1] == 8388607 && m.clipped);
    input[1] = 0;
    raw_transfer(&m, input, output, mode->words);
    master_set(&m, 100);
    (void)master_db_tenths(100);
    assert(m.clipped);
    master_set(&m, 99);
    assert(!m.clipped);
    settle(&m, 99);
    const int negative = (int)((int64_t)-8388608 * GAIN_ONE / m.gain);
    input[0] = negative;
    raw_transfer(&m, input, output, mode->words);
    assert(!m.clipped);
    input[0]--;
    raw_transfer(&m, input, output, mode->words);
    assert(m.clipped && output[0] == -8388608);
    master_set(&m, 98);
    input[0] = -8388608;
    raw_transfer(&m, input, output, mode->words);
    assert(output[0] == -8388608 && m.clipped);
    master_range=MASTER_RANGE_UNITY;
}

#if COMPUTE_BLE
static unsigned causes[AF_COUNT];
void audio_fault(AudioStats *s,unsigned cause) { ++causes[cause]; ++s->faults; }
void dma_input_rejected(unsigned dir,int32_t *p,int n) { (void)dir; (void)p; (void)n; }
void dma_pair_rejected(const int32_t *rx,const int32_t *tx,unsigned n) { (void)rx; (void)tx; (void)n; }
int m3_dma_transfer(Master *m,const int32_t *rx,int32_t *tx,unsigned n)
{
    raw_transfer(m,rx,tx,n);
    return 1;
}
#endif
static void test_dma(void)
{
    AudioStats stats = {0};
#if COMPUTE_BLE
    memset(causes,0,sizeof causes);
#endif
    int32_t ring[4 * MAX_FRAMES * SLOTS] = {0};
    int32_t *tx[] = {ring, ring + mode->words};
    int32_t *rx[] = {ring + 2 * mode->words, ring + 3 * mode->words};
    DmaPair empty = {.mode = mode, .stats = &stats, .base = {rx[0], tx[0]}};
    DmaPair q = empty;
    Master m = {0};
    settle(&m, 100);
    uint32_t clock = UINT32_MAX - mode->period_ticks;
    unsigned bytes = mode->half_bytes;
    for (unsigned block = 0; block < 100000; ++block, clock += mode->period_ticks) {
        unsigned k = block & 1, busy = k ^ 1;
        for (unsigned i = 0; i < mode->words; ++i)
            rx[k][i] = (int32_t)((block * mode->words + i) & 0xffffff) - 8388608;
        Direction first = block % 3 ? TX : RX;
        dma_callback(&q, &m, first, first == RX ? rx[k] : tx[k], bytes, clock, busy * 3);
        dma_callback(&q, &m, 1-first, first == RX ? tx[k] : rx[k], bytes, clock + 40, busy * 3);
        assert(!memcmp(rx[k], tx[k], bytes));
        assert(stats.transfers == block + 1 && !stats.faults);
        if (block) assert(!memcmp(rx[busy], tx[busy], bytes));
    }
    assert(stats.first[TX] + stats.first[RX] == 100000);
    assert(stats.first[RX] && stats.first[TX] && stats.max_pair_ticks == 40);

    dma_callback(&q, &m, TX, tx[0], bytes, clock, 3);
    dma_callback(&q, &m, RX, rx[0], bytes, clock + mode->period_ticks / 2, 3);
    assert(stats.expired == 1 && stats.underruns == 1 && stats.transfers == 100000);
    for (unsigned i = 0; i < mode->words; ++i) assert(!tx[0][i]);
    q = empty;
    dma_callback(&q, &m, TX, tx[0], bytes, clock, 3);
    tx[0][0] = 73; // DMA reclaimed it between callbacks
    dma_callback(&q, &m, RX, rx[0], bytes, clock + 1, 1);
    assert(stats.active_reject && tx[0][0] == 73);
    dma_callback(&q, &m, RX, rx[1], 12, clock + 2, 0);
    dma_callback(&q, &m, TX, tx[1] + 1, bytes, clock + 3, 0);
    assert(stats.bad_address == 2 && !q.pending[TX] && !q.pending[RX]);

    for (Direction dir = RX; dir <= TX; ++dir) {
        q = empty;
        int32_t *first = dir == RX ? rx[0] : tx[0];
        int32_t *next = dir == RX ? rx[1] : tx[1];
        dma_callback(&q, &m, dir, first, bytes, clock, 3);
        dma_callback(&q, &m, dir, next, bytes, clock + mode->period_ticks, 0);
        assert(stats.missing[1-dir]);
        dma_callback(&q, &m, dir, next, bytes, clock + 3 * mode->period_ticks, 0);
        assert(stats.repeated[dir] && stats.long_interval[dir]);
        assert(!q.pending[RX] && !q.pending[TX]);
    }

    // Change gain after the first callback. Old CLIP cannot escape this transaction.
    q = empty;
    memset(rx[0], 0, 2 * bytes);
    dma_callback(&q, &m, RX, rx[0], bytes, clock, 3);
    m.clipped = 1;
    master_set(&m, 25);
    dma_callback(&q, &m, TX, tx[0], bytes, clock + 1, 3);
    assert(!m.clipped && stats.transfers == 100001);
    // Independent RX and TX bank phase (free RX1, free TX0).
    q = empty;
    settle(&m, 100);
    rx[1][0] = -1;
    dma_callback(&q, &m, RX, rx[1], bytes, clock, 2);
    dma_callback(&q, &m, TX, tx[0], bytes, clock + 1, 2);
    assert(tx[0][0] == -1);
#if COMPUTE_BLE
    unsigned total=0;
    for (unsigned i=0;i<AF_COUNT;++i) total+=causes[i];
    assert(total==stats.faults && causes[AF_EXPIRED]==stats.expired);
    assert(causes[AF_ADDRESS]==stats.bad_address && causes[AF_ACTIVE]==stats.active_reject);
    for (unsigned i=0;i<2;++i)
        assert(causes[AF_REPEAT_RX+i]==stats.repeated[i] && causes[AF_INTERVAL_RX+i]==stats.long_interval[i]);
#endif

}

int main(void)
{
    for (unsigned i = 0; i < MODE_COUNT; ++i) {
        mode = &modes[i];
        test_curve();
        test_clip();
        test_graph_headroom();
        test_dma();
    }
    puts("PASS: Master, PCM rails, CLIP, 100000 paired blocks per mode, both orders and injected faults");
}
