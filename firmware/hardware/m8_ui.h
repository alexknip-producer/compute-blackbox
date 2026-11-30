// SPDX-License-Identifier: GPL-3.0-only
// Adapted from EttoreBox firmware/ui.h (draw_play_top, draw_tile,
// draw_info, draw_band, draw_row/draw_bar) and ui_text.h. See NOTICE.md.
// The view reads the live graph only in foreground.
enum { UI_OFF=0x2124, UI_LINE=0x2945, UI_CARD=0x18e3, UI_BAR=0x3186 };
/* rounded box: corners of radius r (0..6) in the background colour bg, one pixel stream per corner row */
static void ui_rbox(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t r, uint16_t col, uint16_t bg)
{
    static const uint8_t IN[7][6] = {{0}, {1}, {1, 0}, {2, 1, 0}, {2, 1, 0, 0}, {3, 2, 1, 1, 0}, {3, 2, 1, 1, 0, 0}};
    if (r > 6u) r = 6u;
    if (2u * r > h) r = h / 2u;
    if (2u * r > w) r = w / 2u;
    for (uint32_t i = 0; i < r; i++) {
        uint32_t k = IN[r][i];
        for (int side = 0; side < 2; side++) {
            uint32_t yy = side ? y + h - 1u - i : y + i;
            if (k) { lcd_rect(x, yy, k, 1, bg); lcd_rect(x + w - k, yy, k, 1, bg); }
            lcd_rect(x + k, yy, w - 2u * k, 1, col);
        }
    }
    lcd_rect(x, y + r, w, h - 2u * r, col);
}

enum { TITLE, PRESET, ROUTE, SCENES, TILES=SCENES+4, FOCUS=TILES+8,
       DETAIL, FOOTER, METER, LABELS, VALUES=LABELS+3, BOXES=VALUES+3 };
typedef struct { char text[40]; unsigned style; char flags; } UiBox;
static UiBox boxes[BOXES] __attribute__((section(".noinit"))); // invalidated on screen entry
static unsigned ui_screen, bar_pixels[3], bar_color[3];

// Fixed box geometry within each screen. Cache the visible text and style so
// polling MIDI and moving Master never repaint the rest of the display.
static void ui_box(unsigned id, unsigned x,unsigned y,unsigned w,unsigned h,
                   const char *text,unsigned scale,uint16_t fg,uint16_t bg,int tile)
{
    char fitted[40];
    unsigned n=0, width=0, pad=tile ? 4 : 2;
    while (text[n] && n+1<sizeof fitted) {
        unsigned c=(unsigned char)text[n];
        if (c<32 || c>126) c='?';
        unsigned advance=font_width[c-32]*scale;
        if (width+advance+2*pad>w) break;
        fitted[n++]=c;
        width+=advance;
    }
    fitted[n]=0;
    // Each style attribute participates independently; scale also affects fit.
    UiBox *b=boxes+id;
    unsigned style=((unsigned)fg<<16)|bg;
    char flags=(char)(scale+4*tile);
    if (b->flags==flags && b->style==style && !memcmp(b->text,fitted,n+1)) return;
    if (!tile && b->flags==flags && b->style==style) {
        lcd_update_text(x+pad,y+(h-LCD_FONT_HEIGHT*scale)/2,fitted,b->text,fg,bg,scale);
        return;
    }
    memcpy(b->text,fitted,n+1); b->flags=flags; b->style=style;
    if (tile) {
        uint16_t rim=tile==2 ? WHT : BLK;
        ui_rbox(x,y,w,h,4,rim,BLK);
        ui_rbox(x+2,y+2,w-4,h-4,3,bg,rim);
    } else lcd_rect(x,y,w,h,bg);
    lcd_text(tile ? x+(w-width)/2 : x+pad,y+(h-LCD_FONT_HEIGHT*scale)/2,fitted,fg,bg,scale);
}

static unsigned title_scale(const char *s,unsigned room)
{
    unsigned width=0;
    for (;*s;++s) width+=font_width[(unsigned char)*s-32];
    return 2*width+4<=room ? 2 : 1;
}

static const char *slot_title(unsigned slot)
{
    if (fx_live.slot[slot]) return (const char *)fx_live.slot[slot]->image+40;
    return (llp_missing & (1u<<slot)) ? "Missing LLFX" : "Empty slot";
}

// Category colours from EttoreBox ui_colors.h; unknown categories use COMPUTE yellow.
static uint16_t slot_color(FxInstance *inst)
{
    if (!inst) return UI_OFF;
    const uint8_t *name=inst->image+40;
    unsigned i=0;
    while (i<20 && name[i]) ++i;
    if (i+4>20) return YEL;
    const uint8_t *cat=name+i+1;
    static const struct { char prefix[4]; uint16_t rgb; } colors[]={
        {"MOD",0x7d5f},{"DLY",0x47ff},{"REV",0x8fe0},{"CAB",0xcc4a},
        {"EQ",0x6fe8},{"AMP",0xfb20},{"PIT",0xc31f},{"CMP",0x5d9f},{"DRV",0xfe00},{"DRI",0xfe00}
    };
    for (unsigned j=0;j<sizeof colors/sizeof colors[0];++j)
        if (!memcmp(cat,colors[j].prefix,3)) return colors[j].rgb;
    return YEL;
}

static void ui_scene_strip(void)
{
    for (unsigned i=0;i<4;++i) {
        char scene[]={(char)('A'+i),0};
        int current=i==llp_edit.scene;
        ui_box(SCENES+i,89+37*i,26,35,25,scene,1,current?BLK:WHT,current?YEL:UI_OFF,1);
    }
}

static void ui_tiles(unsigned selected,int move)
{
    unsigned slots[FX_SLOTS], count=0, focus=0;
    for (unsigned i=0;i<FX_SLOTS;++i) {
        if (fx_live.slot[i] || (llp_missing & (1u<<i)) || (move && i==selected)) {
            if (i==selected) focus=count;
            slots[count++]=i;
        }
    }
    // The same banks of tiles show both branches in parallel mode.
    // Invalidate geometry on page entry or when the topology changes.
    static unsigned layout=~0u;
    unsigned shape=fx_live.parallel ? 2 : count ? 1 : 0;
    if (!boxes[TILES].flags || layout!=shape) {
        layout=shape;
        lcd_rect(0,112,240,54,BLK);
        memset(boxes+TILES,0,8*sizeof *boxes);
        if (layout==2) {
            lcd_rect(4,138,26,2,UI_LINE); lcd_rect(210,138,26,2,UI_LINE);
            lcd_rect(29,124,2,28,UI_LINE); lcd_rect(209,124,2,28,UI_LINE);
            lcd_rect(30,124,180,2,UI_LINE); lcd_rect(30,151,180,2,UI_LINE);
        } else if (!layout) lcd_rect(5,138,230,2,UI_LINE);
    }
    if (!layout) {
        ui_box(TILES,69,125,102,26,"Dry thru",1,WHT,UI_OFF,1);
        return;
    }
    int parallel=layout==2;
    unsigned tiles=parallel ? 2 : 8;
    for (unsigned k=0;k<tiles;++k) {
        unsigned index=(focus/8)*8+k;
        uint16_t bg=BLK, fg=WHT;
        char label[30]="";
        int tile=0;
        if (parallel || index<count) {
            unsigned slot=parallel ? k : slots[index];
            const char *name=slot_title(slot);
            char *end=number(label,slot+1);
            *end++=' ';
            while ((*end++=*name++)) {}
            int on=fx_live.slot[slot] && (fx_live.enabled & (1u<<slot));
            bg=on ? slot_color(fx_live.slot[slot]) : UI_OFF; fg=on ? BLK : WHT;
            tile=slot==selected ? 2 : 1;
        }
        ui_box(TILES+k,parallel?48:2+59*(k%4),112+27*(parallel?k:k/4),parallel?144:58,26,label,1,fg,bg,tile);
    }
}

static void ui_play_chain(unsigned position,unsigned clipped,unsigned faults)
{
    char preset[17], line[32]="LLP ";
    if (llp_active>=0) number(line+4,llp_active+1);
    else memcpy(line+4,"--",3);
    ui_box(TITLE,3,24,85,28,line,1,YEL,BLK,0);
    ui_scene_strip();
    preset_name(&llp_edit,preset);
    const char *title=page==CHAIN_VIEW ? "CHAIN" : *preset ? preset : llp_active<0 ? "Live chain" : "Untitled";
    ui_box(PRESET,3,51,234,40,title,title_scale(title,234),WHT,BLK,0);
    ui_box(ROUTE,3,91,234,20,fx_live.parallel ? "IN  /  PARALLEL  /  OUT" : "IN  >  SERIAL  >  OUT",1,WHT,BLK,0);
    unsigned slot=page==PLAY ? fx_selected : chain_level==CH_DEST ? chain_choice : chain_cursor;
    ui_tiles(slot,page==CHAIN_VIEW && chain_level==CH_DEST);
    const char *focus=page==PLAY ? (service>=FX_SERVICE ? slot_title(fx_selected) : panel_service_name()) :
        chain_level==CH_BLOCKS && slot<FX_SLOTS ? slot_title(slot) : chain_action_label();
    ui_box(FOCUS,3,166,234,26,focus,1,BLK,YEL,0);
    if (page==CHAIN_VIEW) {
        const char *detail=chain_message ? chain_message : "Push PARA to select";
        if (chain_level==CH_LIBRARY) detail=library_choice(chain_choice) ? (const char *)library.entries[chain_choice].name : "Unavailable";
        else if (chain_level==CH_ROUTING) detail=chain_choice ? "Parallel" : "Serial";
        else if (chain_level==CH_DEST || (chain_level==CH_ACTION && slot<FX_SLOTS)) {
            char *end=number(line,slot+1); *end++=' ';
            const char *name=slot_title(slot); while ((*end++=*name++)) {}
            detail=line;
        }
        ui_box(DETAIL,3,193,234,22,detail,1,WHT,BLK,0);
        ui_box(FOOTER,3,216,234,22,"PARA select   HOME back",1,WHT,BLK,0);
    } else {
        memcpy(line,"VOL ",4);
        char *end=number(line+4,position);
        *end++='%'; *end=0;
        if (clipped) memcpy(end," CLIP",6);
        ui_box(DETAIL,3,193,139,22,line,1,clipped?RED:WHT,BLK,0);
        memcpy(line,"CPU ",4);
        end=number(line+4,cpu0_percent<0?0:(unsigned)cpu0_percent);
        *end++='%'; *end=0;
        ui_box(METER,142,193,95,22,line,1,WHT,BLK,0);
        ui_box(FOOTER,3,216,234,22,adaptive_warning ? adaptive_reason : faults ? "DMA faults: see CPU" : llp_active>=0 ? "Feet: scene   PARA: open" : "Turn: select   PARA: open",1,WHT,BLK,0);
    }
}

static void ui_edit(void)
{
    FxInstance *inst=fx_live.slot[fx_selected];
    unsigned count=inst->image[32], first=(fx_field/3)*3;
    int enabled=!!(fx_live.enabled & (1u<<fx_selected));
    uint16_t color=slot_color(inst);
    ui_box(TITLE,0,25,182,29,slot_title(fx_selected),1,BLK,color,0);
    ui_box(DETAIL,182,25,58,29,enabled?"ON":"OFF",1,enabled?BLK:WHT,enabled?color:UI_OFF,0);
    for (unsigned i=0;i<3;++i) {
        unsigned k=first+i, y=56+53*i;
        const char *label="";
        char val[16]="";
        uint16_t bg=UI_OFF, fill=UI_LINE;
        unsigned width=0;
        if (k<count) {
            FxControl c=fx_control(inst->image,k);
            unsigned value=fx_get(inst,k);
            label=(const char *)fx_param(inst->image,k);
            const char *choice=fx_choice(inst->image,k,value);
            if (choice) memcpy(val,choice,12);
            else {
                char *end=number(val,value);
                if (c.ms) memcpy(end," ms",4);
            }
            if (k==fx_field) { bg=UI_CARD; fill=YEL; } else { bg=BLK; fill=WHT; }
            if (c.max>c.min) width=220*(value-c.min)/(c.max-c.min);
        } else bg=BLK;
        ui_box(LABELS+i,4,y,120,40,label,1,k==fx_field?YEL:WHT,bg,0);
        ui_box(VALUES+i,124,y,112,40,val,title_scale(val,112),WHT,bg,0);
        if (bar_pixels[i]!=width || bar_color[i]!=fill) {
            lcd_rect(10,y+42,220,4,k<count?UI_BAR:BLK);
            if (width) lcd_rect(10,y+42,width,4,fill);
            bar_pixels[i]=width; bar_color[i]=fill;
        }
    }
    ui_box(FOOTER,3,216,183,22,!count?"No parameters":page==FX_EDIT?"EDIT   MOD: coarse":"PARA: edit",1,page==FX_EDIT?YEL:WHT,BLK,0);
    char index[12]="";
    if (count) {
        char *end=number(index,fx_field+1); *end++='/'; number(end,count);
    }
    ui_box(METER,186,216,51,22,index,1,WHT,BLK,0);
}

static int ui_graphic(unsigned position,unsigned clipped,unsigned faults,uint32_t now)
{
    static uint32_t painted_at;
    unsigned screen=page==PLAY ? 1 : page==CHAIN_VIEW ? 2 :
        (page==FX_VIEW || page==FX_EDIT) && fx_live.slot[fx_selected] ? 3 : 0;
    if (!screen) return 0;
    if (screen!=ui_screen) {
        lcd_rect(0,24,240,216,BLK);
        memset(boxes,0,sizeof boxes);
        memset(bar_pixels,0xff,sizeof bar_pixels);
        ui_screen=screen;
        panel_dirty=1;
    }
    if (panel_dirty || now-painted_at>=100) {
        if (screen==3) ui_edit(); else ui_play_chain(position,clipped,faults);
        painted_at=now; panel_dirty=0;
    }
    return 1;
}
