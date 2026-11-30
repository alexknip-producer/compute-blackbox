// SPDX-License-Identifier: GPL-3.0-only
// EttoreBox openpocket.c ADC ladder and px_lights.h 74HC595 wiring.
#include "ettore/px_leds.h"

static unsigned ladder_decode(int raw)
{
    static const int center[]={617,706,788};
    static const unsigned key[]={KEY_CAB,KEY_DLY,KEY_REV};
    int distance=43;
    unsigned result=0;
    for (unsigned i=0;i<3;++i) {
        int d=raw-center[i];
        if (d<0) d=-d;
        if (d<distance) { distance=d; result=key[i]; }
    }
    return result;
}

static void panel_lights(unsigned now)
{
    static unsigned last;
    if (!panel_dirty && now-last<50) return;
    last=now;
    unsigned lit=page==TUNER && !(now/250%2);
    for (unsigned key=0;key<6;++key) {
        int slot=shortcut_slot(key);
        if (slot>=0 ? (fx_live.enabled & (1u<<slot)) : (!key && gate.enabled))
            lit |= 2u<<key;
    }
    uint8_t wire=(uint8_t)~lit;
    if (wire!=leds_byte) leds_write(wire);
}

// One SAR shared with Master and battery. Discard the first conversion
// following either mux change, without busy-waiting on the panel thread.
static unsigned sar_phase;
static int master_sample=-1;
static void panel_sample(void)
{
    if (!sar_phase) {
        fm1_adc_start(9,FM1_ADC_CON_SDK);
        sar_phase=1;
    } else if (fm1_adc_done()) {
        int value=fm1_adc_take();
        if (sar_phase==2) analog_key=ladder_decode(value);
        if (sar_phase==4) { master_sample=value; sar_phase=5; return; }
        ++sar_phase;
        fm1_adc_start(sar_phase==2 ? 9 : 2,FM1_ADC_CON_SDK);
    }
}
