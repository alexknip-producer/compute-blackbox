// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>

// Settings are indices into the panel choices. Zero selects AUTO independently.
enum { GATE_CHOICES = 5 };
typedef struct {
    unsigned enabled, attack, release;
    float gain, envelope, floor;
    unsigned hold, open;
} SmartGate;

extern const char *const gate_attack_label[GATE_CHOICES];
extern const char *const gate_release_label[GATE_CHOICES];
void gate_process(SmartGate *g, const int32_t *detector, const int32_t *input,
                  int32_t *output, unsigned frames);
