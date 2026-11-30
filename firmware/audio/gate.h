// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

// Each control uses index zero for AUTO. Manual thresholds are stereo peak dBFS.
enum { GATE_CHOICES = 5, GATE_MIN_DB = -84, GATE_MAX_DB = -12, GATE_STEP_DB = 3,
       GATE_THRESHOLDS = 2 + (GATE_MAX_DB - GATE_MIN_DB) / GATE_STEP_DB };
typedef struct {
    unsigned enabled, threshold, attack, release;
    float gain, envelope, floor;
    unsigned hold, open, prime;
} SmartGate;

extern const char *const gate_attack_label[GATE_CHOICES];
extern const char *const gate_release_label[GATE_CHOICES];
void gate_process(SmartGate *g, const int32_t *detector, const int32_t *input,
                  int32_t *output, unsigned frames);
