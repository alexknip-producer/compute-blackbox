// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "dsp.h"

// Exponential RC sweep. A zero pole passes the current sample exactly.
INLINE float input_rolloff_pole(unsigned knob)
{
    float tau=.4f*(exp2_control(knob*.05f)-1.f);
    return tau/(1.f+tau);
}
