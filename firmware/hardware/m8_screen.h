// SPDX-License-Identifier: GPL-3.0-only
#include "boot_logo.h"

static void startup_wordmark(void)
{
    lcd_win((240-LOGO_W)/2,(240-LOGO_H)/2,LOGO_W,LOGO_H);
    for (unsigned y=0; y<LOGO_H; ++y)
        for (unsigned x=0; x<LOGO_W; ++x)
            lcd_px(logo_bits[(y/LOGO_SCALE)*LOGO_STRIDE+x/(8*LOGO_SCALE)] & (128u>>((x/LOGO_SCALE)%8)) ? YEL : BLK);
    lcd_end();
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
        char label[16]="DMA --";
        if (mode>=0) number(label+4,modes[mode].frames);
        lcd_rect(135,3,105,20,BLK);
        lcd_text(135,3,label,WHT,BLK,1);
        last_mode=mode;
    }
}
