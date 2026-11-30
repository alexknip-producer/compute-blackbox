// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

// LLFX 1.1: process 8 or 16 stereo frames in place before returning. All pointers are CPU0 SRAM. State starts zeroed.
typedef void LlfxProcess(void *state, const uint8_t *parameters,
                         int32_t *stereo, unsigned frames);
LlfxProcess llfx_process;

// Signed 24-bit inputs have room for the sum. Equal channels retain unity gain.
static inline int32_t llfx_mono(const int32_t *frame)
{
    return (frame[0] + frame[1]) >> 1;
}

// Port profile 2 (module manifest: "host_controls": true).
// The first 16 bytes remain parameter values. Byte 16 is the wet reset.
enum { LLFX_BPM=17, LLFX_FOOT_HELD=18, LLFX_FOOT_PRESSES=19,
       LLFX_PROCESS_BYTES=21, LLFX_FOOT_UP=0, LLFX_FOOT_DOWN=1,
       LLFX_MIN_BPM=30, LLFX_MAX_BPM=250, LLFX_DEFAULT_BPM=120 };
static inline unsigned llfx_master_bpm(const uint8_t *p) { return p[LLFX_BPM]; }
static inline unsigned llfx_foot_held(const uint8_t *p,unsigned foot)
{ return (p[LLFX_FOOT_HELD]>>foot)&1u; }
static inline uint8_t llfx_foot_presses(const uint8_t *p,unsigned foot)
{ return p[LLFX_FOOT_PRESSES+foot]; }

// ABI 1.4 fields are unsigned absolute values, least-significant bit first.
static inline unsigned llfx_bits(const uint8_t *values, unsigned bit, unsigned width)
{
    unsigned word=values[bit/8], span=bit%8+width;
    if (span>8) word|=(unsigned)values[bit/8+1]<<8;
    if (span>16) word|=(unsigned)values[bit/8+2]<<16;
    return (word>>(bit%8)) & ((1u<<width)-1);
}
