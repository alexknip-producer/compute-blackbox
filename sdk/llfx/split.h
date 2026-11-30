// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

// ABI 1.3 SPL1. All addresses are native pi32v2 pointers. The host owns
// buffers and resource lifetimes. Modules retain only their private state.
typedef struct {
    const uint8_t *parameters; // little-endian u16 controls
    const void *resource;      // validated immutable asset for this block
    const void *constants;     // aligned package data
    const float *tail;         // aligned interleaved stereo return, or NULL
    uint32_t reset;            // start of a new head stream / resource
} LlfxHeadContext;

typedef struct {
    const uint8_t *parameters;
    const void *resource;
    const void *constants;
    const int32_t *input; // captured before the head processes it
    float *output;        // wet only, signed 24-bit PCM amplitude units
    uint32_t begin, end;  // consecutive half-open phase range
    uint32_t reset;       // discontinuity, applies at begin == 0
} LlfxTailJob;

typedef void LlfxHeadProcess(void *, const LlfxHeadContext *, int32_t *, unsigned);
typedef void LlfxTailProcess(void *, const LlfxTailJob *);
LlfxHeadProcess llfx_head;
LlfxTailProcess llfx_tail;
