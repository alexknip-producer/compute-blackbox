// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

// LLFX 1.1: process 8 or 16 stereo frames in place before returning. All pointers are CPU0 SRAM. State starts zeroed.
typedef void LlfxProcess(void *state, const uint8_t *parameters,
                         int32_t *stereo, unsigned frames);
LlfxProcess llfx_process;

// ABI 1.4 fields are unsigned absolute values, least-significant bit first.
static inline unsigned llfx_bits(const uint8_t *values, unsigned bit, unsigned width)
{
    unsigned word=values[bit/8], span=bit%8+width;
    if (span>8) word|=(unsigned)values[bit/8+1]<<8;
    if (span>16) word|=(unsigned)values[bit/8+2]<<16;
    return (word>>(bit%8)) & ((1u<<width)-1);
}
