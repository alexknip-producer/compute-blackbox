// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "boot_logo.h"

static void wordmark_strip(unsigned left,unsigned width,uint16_t ink)
{
    lcd_win((240-LOGO_W)/2+left,(240-LOGO_H)/2,width,LOGO_H);
    for (unsigned y=0; y<LOGO_H; ++y)
        for (unsigned x=left; x<left+width; ++x)
            lcd_px(logo_bits[(y/LOGO_SCALE)*LOGO_STRIDE+x/(8*LOGO_SCALE)] & (128u>>((x/LOGO_SCALE)%8)) ? ink : BLK);
    lcd_end();
}

// Called on the panel tick during the existing 1250 ms splash.
static unsigned startup_step(unsigned elapsed,unsigned previous)
{
    unsigned phase=elapsed/160;
    if (phase>7) phase=7;
    if (phase==previous) return phase;
    // Each Pono glyph spans three bitmap columns followed by one separator.
    if (previous<7) wordmark_strip(previous*4*LOGO_SCALE,3*LOGO_SCALE,YEL);
    if (phase<7) wordmark_strip(phase*4*LOGO_SCALE,3*LOGO_SCALE,WHT);
    leds_write((uint8_t)~(phase<7 ? 1u<<phase : 127u));
    return phase;
}

// Black Box / Pocket X stock divider on PC9, source: EttoreBox openpocket.c.
static int battery_percent(void)
{
    static int filtered;
    int sum=0, count=0;
    (void)fm1_adc_read(8);
    for (unsigned i=0; i<8; ++i) {
        int raw=fm1_adc_read(8);
        if (raw>=0) { sum+=raw; ++count; }
    }
    if (!count || sum/count<100) { filtered=0; return -1; }
    int raw=sum/count;
    filtered=filtered ? (3*filtered+4*raw)/4 : 4*raw;
    raw=filtered/4;
    return raw<528 ? 0 : raw>635 ? 100 : (raw*100-52700)/109;
}

static uint16_t dma_indicator_color(unsigned frames)
{
    switch (frames) {
    case 8:   return 0x04a4; // dark green
    case 16:  return 0x87f0; // light green
    case 32:  return 0xbfa3; // yellow-green
    case 64:  return YEL;
    case 128: return RED;
    default:  return WHT;
    }
}

static void status_bar(int battery, int mode)
{
    static int last_battery=-2, last_mode=-2;
    if (battery!=last_battery) {
        char label[16]="BAT --";
        if (battery>=0) {
            char *end=number(label+4,battery);
            *end++='%'; *end=0;
        }
        lcd_rect(8,3,105,20,BLK);
        lcd_text(8,3,label,WHT,BLK,1);
        last_battery=battery;
    }
    if (mode!=last_mode) {
        enum { RIGHT=240-4 };
        static unsigned previous_x=RIGHT;
        char label[12]="--";
        unsigned frames=mode>=0 ? modes[mode].frames : 0;
        if (frames) number(label,frames);
        unsigned x=RIGHT;
        for (const char *c=label; *c; ++c) x-=font_width[*c-32];
        if (previous_x<x) lcd_rect(previous_x,3,x-previous_x,LCD_FONT_HEIGHT,BLK);
        lcd_text(x,3,label,dma_indicator_color(frames),BLK,1);
        previous_x=x;
        last_mode=mode;
    }
}
