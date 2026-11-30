// SPDX-License-Identifier: GPL-3.0-only
// Feed the production foreground renderer a recording LCD, after the register
// model has recalled a populated LLP. Check incremental paint and panel gestures.
#undef lcd_rect
#undef lcd_text
static unsigned ui_pixels, ui_left;
static void lcd_rect(unsigned x,unsigned y,unsigned w,unsigned h,uint16_t color)
{
    assert(x+w<=240 && y+h<=240);
    ui_pixels+=w*h;
    (void)color;
}
static void lcd_win(unsigned x,unsigned y,unsigned w,unsigned h)
{
    assert(!ui_left && x+w<=240 && y+h<=240);
    ui_left=w*h;
}
static void lcd_px(uint16_t c) { assert(ui_left); --ui_left; ++ui_pixels; (void)c; }
static void lcd_end(void) { assert(!ui_left); }
#define RED 0xf800
#include "../firmware/hardware/lcd_text.h"
#include "../firmware/hardware/lcd_value.h"
#include "../firmware/hardware/m8_ui.h"

static void test_display(void)
{
    panel_home();
    service=CHAIN_SERVICE;
    assert(ui_graphic(50,0,0,100) && ui_pixels);
    ui_pixels=0;
    assert(ui_graphic(50,0,0,200) && !ui_pixels);
    assert(ui_graphic(51,0,0,300) && ui_pixels && ui_pixels<2000);
    panel_push();
    assert(page==CHAIN_VIEW && ui_graphic(51,0,0,400));
    while (chain_cursor!=0) panel_turn(1);
    panel_push(); panel_push();
    assert(page==FX_VIEW && ui_graphic(51,0,0,500));
    panel_push();
    assert(page==FX_EDIT);
    panel_adjust(1,1);
    ui_graphic(51,0,0,600);
    chain_panel_back();
    assert(page==CHAIN_VIEW && ui_graphic(51,0,0,700));
    chain_panel_back();
    assert(page==PLAY);
    // A pedal may have sixteen distinct slots or a missing instance at any position.
    fx_live.slot[FX_SLOTS-1]=0;
    llp_missing|=1u<<(FX_SLOTS-1);
    chain_panel_open();
    while (chain_cursor!=FX_SLOTS-1) panel_turn(1);
    ui_graphic(51,0,0,800);
    assert(!strcmp(boxes[FOCUS].text,"Missing LLFX"));
    fx_live.parallel=1;
    ui_graphic(51,0,0,1000);
    assert(strstr(boxes[ROUTE].text,"PARALLEL"));
    puts("PASS 240x240 PLAY/CHAIN/EDIT, scene and slot display, missing LLFX, parallel layout and incremental Master paint");
}
