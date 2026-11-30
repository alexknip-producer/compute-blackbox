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

static void status_bar(int battery,int mode,unsigned clip,unsigned volume,uint32_t now)
{
    static unsigned last_volume=101;
    static uint32_t volume_at, checked;
    static const char *last_title;
    static char last_middle[12], last_right[16];
    static uint16_t last_color;
    if (panel_dirty || now-checked>=200) {
        ui_unsaved=sound_changed();
        checked=now;
    }
    if (volume!=last_volume) {
        if (last_volume!=101) volume_at=now;
        last_volume=volume;
    }
    const char *title=page==PLAY ? (live_mode?"LIVE":"MAIN") :
        page==CHAIN_VIEW?"CHAIN":page==FX_EDIT?"EDIT FX":page==FX_VIEW?"FX":
        page==LIVE_BANK || page==LLP_VIEW?"PRESETS":page==DIRECT_VIEW?"LLFX":
        page==TUNER?"TUNER":page==CPU_VIEW?"CPU":page==CONFIRM_VIEW?"REVIEW":"SETTINGS";
    if (mode<0) title="STOPPED";
    if (title!=last_title) {
        ft_box(4,4,74,title,&FT_SM,YEL,BLK,0);
        last_title=title;
    }
    char middle[12]={0};
    char *end=slot_number(middle,llp_active);
    if (ui_unsaved) *end++='*';
    if (llp_active>=0) {*end++='/'; *end++='A'+llp_edit.scene;}
    *end=0;
    if (clip) memcpy(middle,"CLIP",5);
    if (memcmp(middle,last_middle,sizeof middle)) {
        ft_box(79,4,67,middle,&FT_SM,clip?RED:WHT,BLK,1);
        memcpy(last_middle,middle,sizeof middle);
    }
    char right[16]="BAT --";
    uint16_t color=UI_DIM;
    if (page==CPU_VIEW && mode>=0) {
        memcpy(right,"DMA ",4); number(right+4,modes[mode].frames);
        color=dma_indicator_color(modes[mode].frames);
    } else if (volume_at && now-volume_at<1000) {
        memcpy(right,"VOL ",4); end=number(right+4,volume); memcpy(end,"%",2);
    } else if (battery>=0) {end=number(right+4,battery); memcpy(end,"%",2);}
    if (color!=last_color || memcmp(right,last_right,sizeof right)) {
        ft_box(147,4,89,right,&FT_SM,color,BLK,2);
        memcpy(last_right,right,sizeof right); last_color=color;
    }
}
