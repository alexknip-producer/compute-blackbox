// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

// LLFX 1.1: process 8 or 16 stereo frames in place before returning. All pointers are CPU0 SRAM. State starts zeroed.
typedef void LlfxProcess(void *state, const uint8_t *parameters,
                         int32_t *stereo, unsigned frames);
LlfxProcess llfx_process;
