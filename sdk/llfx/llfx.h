// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

// LLFX 1.0 process ABI. All pointers are CPU0 SRAM. State starts zeroed.
typedef void LlfxProcess(void *state, const uint8_t *parameters,
                         int32_t *stereo, unsigned frames);
LlfxProcess llfx_process;
