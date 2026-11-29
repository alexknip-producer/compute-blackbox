// SPDX-License-Identifier: GPL-3.0-only
#include "gate.h"
static SmartGate gate;
static int m3_available(void)
{
    return active_mode == BOOT_MODE && dma.mode && dma.mode->rate == 48000 &&
           dma.mode->frames == 16;
}

void m3_transfer(Master *m, const int32_t *rx, int32_t *tx, unsigned words)
{
    if (gate.enabled && m3_available()) {
        gate_process(&gate, rx, rx, tx, words / 2);
        rx = tx;
    }
    raw_transfer(m, rx, tx, words);
}
