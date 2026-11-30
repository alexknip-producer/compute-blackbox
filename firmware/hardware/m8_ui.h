// SPDX-License-Identifier: GPL-3.0-only
// EttoreBox ui.h: draw_play_top, draw_tile, draw_info, draw_band, draw_row,
// draw_bar and the preset browser. Shared strips let HOME reuse the LCD image.
#include "ettore/ui_text.h"

enum { UI_CARD=0x2104, UI_TRACK=0x4208, UI_DIM=0xad55 };
enum { SMALL, MEDIUM, NAME, DIGITS };
static const op_font *const faces[]={&FT_SM,&FT_MD,&FT_NM,&FT_XL};
enum { FLAT, TILE, SELECTED };
typedef struct {
    char text[40];
    uint16_t fg,bg,bar_color;
    uint8_t width,font,shape,bar; // bar: pixel length + 1, zero disables
} UiCell;
enum { ROWS=6, COLS=4 };
typedef UiCell UiRow[COLS];
static UiRow target[ROWS] __attribute__((section(".noinit")));
static UiRow glass[ROWS] __attribute__((section(".noinit")));
static const uint8_t row_y[]={24,74,108,141,174,213,240};
static unsigned ui_screen, next_row;

static void cell(unsigned row,unsigned col,unsigned w,const char *s,unsigned face,
                 uint16_t fg,uint16_t bg,unsigned shape)
{
    UiCell *c=&target[row][col];
    unsigned n=0;
    while (s[n] && n<sizeof c->text-1) { c->text[n]=s[n]; ++n; }
    c->text[n]=0;
    c->width=w; c->font=face; c->shape=shape; c->fg=fg; c->bg=bg;
}

static void line(unsigned row,const char *s,unsigned face,uint16_t fg,uint16_t bg)
{
    memset(target[row],0,sizeof(UiRow));
    cell(row,0,240,s,face,fg,bg,FLAT);
}

static void paint_cell(unsigned x,unsigned y,unsigned h,const UiCell *c,const UiCell *old)
{
    unsigned w=c->width, tile=c->shape!=FLAT, pad=tile?5:6;
    if (c->bar && old->bar && !tile && old->shape==FLAT && w==old->width &&
        c->fg==old->fg && c->bg==old->bg && c->font==old->font &&
        c->bar_color==old->bar_color && !memcmp(c->text,old->text,sizeof c->text)) {
        unsigned lo=c->bar<old->bar ? c->bar : old->bar;
        unsigned hi=c->bar>old->bar ? c->bar : old->bar;
        lcd_rect(x+pad+lo-1,y+h-5,hi-lo,3,c->bar>old->bar ? c->bar_color : UI_TRACK);
        return;
    }
    unsigned font=c->font;
    while (font>SMALL && ft_width(faces[font],c->text)>w-2*pad) --font;
    const op_font *f=faces[font];
    int fresh=c->bg!=old->bg || c->shape!=old->shape || w!=old->width;
    unsigned room=w-2*pad, tw=ft_width(f,c->text);
    if (tw>room) tw=room;
    unsigned ty=y+(h-f->h)/2-(c->bar && h>=f->h+6u ? 3:0);
    int stacked=tile && w==60 && !memcmp(c->text,"+ ADD FX",9);
    if (stacked || (old->shape!=FLAT && !memcmp(old->text,"+ ADD FX",9))) fresh=1;
    if (fresh && tile) {
        lcd_rect(x,y,w,2,BLK); lcd_rect(x,y+h-2,w,2,BLK);
        lcd_rect(x,y+2,1,h-4,BLK); lcd_rect(x+w-1,y+2,1,h-4,BLK);
        if (c->shape==SELECTED) {
            ui_rbox(x+1,y+2,w-2,h-4,5,WHT,BLK);
            ui_rbox(x+3,y+4,w-6,h-8,3,c->bg,WHT);
        } else ui_rbox(x+1,y+2,w-2,h-4,5,c->bg,BLK);
    } else if (fresh) {
        // ft_box writes an opaque rectangle. Clear only its four margins.
        if (!tw) lcd_rect(x,y,w,h,c->bg);
        else {
            lcd_rect(x,y,w,ty-y,c->bg);
            lcd_rect(x,ty,pad,f->h,c->bg);
            lcd_rect(x+pad+tw,ty,w-pad-tw,f->h,c->bg);
            lcd_rect(x,ty+f->h,w,y+h-ty-f->h,c->bg);
        }
    } else {
        // Erase just the preceding glyph box if the alignment/face changes.
        unsigned kind=old->font;
        while (kind>SMALL && ft_width(faces[kind],old->text)>room) --kind;
        unsigned ow=ft_width(faces[kind],old->text);
        if (ow>room) ow=room;
        unsigned oy=y+(h-faces[kind]->h)/2-(old->bar && h>=faces[kind]->h+6u ? 3:0);
        if (ow && (kind!=font || oy!=ty || (tile && ow!=tw)))
            lcd_rect(x+pad+(tile?(room-ow)/2:0),oy,ow,faces[kind]->h,c->bg);
        else if (ow>tw) lcd_rect(x+pad+tw,ty,ow-tw,f->h,c->bg);
        if (old->bar && !c->bar) lcd_rect(x+pad,y+h-5,room,3,c->bg);
    }
    if (stacked) {
        unsigned top=y+(h-2*f->h)/2;
        ft_box(x+pad,top,room,"+ ADD",f,c->fg,c->bg,1);
        ft_box(x+pad,top+f->h,room,"FX",f,c->fg,c->bg,1);
        return;
    }
    if (tw) ft_box(x+pad+(tile?(room-tw)/2:0),ty,tw,c->text,f,c->fg,c->bg,0);
    if (c->bar) {
        lcd_rect(x+pad,y+h-5,room,3,UI_TRACK);
        if (c->bar>1) lcd_rect(x+pad,y+h-5,c->bar-1,3,c->bar_color);
    }
}

static const char *slot_title(unsigned i)
{
    return fx_live.slot[i] ? (const char *)fx_live.slot[i]->image+40 :
           llp_missing & (1u<<i) ? "Missing LLFX" : "Empty slot";
}
static uint16_t category_color(const char *cat)
{
    static const struct {char key[4]; uint16_t rgb;} palette[]={
        {"MOD",0x7d5f},{"DLY",0x47ff},{"DEL",0x47ff},{"REV",0x8fe0},{"CAB",0xcc4a},{"AMP",0xfb20},
        {"PIT",0xc31f},{"COM",0x5d9f},{"CMP",0x5d9f},{"DRV",0xfe00},{"DRI",0xfe00},
        {"SYN",0xf8b2},{"EQ",0x6fe8},{"SFX",0xfb1a}
    };
    for (unsigned i=0;i<sizeof palette/sizeof *palette;++i)
        if (!memcmp(cat,palette[i].key,3)) return palette[i].rgb;
    unsigned hash=0;
    for (;*cat;++cat) hash=hash*33+(unsigned char)*cat;
    return hash ? palette[hash%(sizeof palette/sizeof *palette)].rgb : YEL;
}

static void chain_tiles(unsigned select,int show_empty)
{
    unsigned slots[FX_SLOTS],n=0,at=0;
    for (unsigned i=0;i<FX_SLOTS;) {
        unsigned first=i++;
        if (!chain_present(first)) {
            if (!show_empty) continue;
            while (i<FX_SLOTS && !chain_present(i)) ++i;
            // One tile per free run. PARA still visits every position inside it.
            if (select>=first && select<i) first=select;
        }
        if (first==select) at=n;
        slots[n++]=first;
    }
    if (fx_live.parallel) {slots[0]=0;slots[1]=1;n=2;}
    unsigned cols=fx_live.parallel ? 1 : 4;
    for (unsigned k=0;k<cols*2;++k) {
        unsigned i=at-at%(cols*2)+k, row=2+k/cols, col=k%cols, w=240/cols;
        if (i>=n) {cell(row,col,w,"",SMALL,WHT,BLK,FLAT);continue;}
        unsigned slot=slots[i];
        if (show_empty && !chain_present(slot)) {
            cell(row,col,w,"+ ADD FX",SMALL,YEL,UI_CARD,slot==select?SELECTED:TILE);
            continue;
        }
        char cat[21]={0},label[36];
        if (fx_live.slot[slot]) panel_category(fx_live.slot[slot]->image+40,cat);
        char *s=number(label,slot+1); *s++=' ';
        const char *tag=fx_live.parallel ? slot_title(slot) : *cat ? cat : fx_live.slot[slot] ? "FX" : "--";
        while ((*s++=*tag++)) {}
        uint16_t color=category_color(cat);
        int on=fx_live.slot[slot] && (fx_live.enabled & (1u<<slot));
        cell(row,col,w,label,SMALL,on?BLK:ft_mix(color,UI_CARD,11),on?color:UI_CARD,slot==select?SELECTED:TILE);
    }
    if (!n) line(2,"IN    >    Dry thru    >    OUT",MEDIUM,UI_DIM,BLK);
}

static void preset_top(unsigned index,const char *name)
{
    char num[]="--";
    if (index<LLP_SLOTS) { num[0]='0'+(index+1)/10;num[1]='0'+(index+1)%10; }
    cell(0,0,92,num,index<LLP_SLOTS?DIGITS:NAME,YEL,BLK,FLAT);
    cell(0,1,148,name,NAME,WHT,BLK,FLAT);
}

// EttoreBox draw_live: two columns, fixed tile geometry and a cache per tile.
// Each foreground pass paints at most one region. Text bands are opaque so
// a scene never flashes its background first and its label a second time.
enum { LIVE_SCREEN=7, LIVE_TOP=74, LIVE_TILE_W=120, LIVE_TILE_H=83 };

static void live_header(int index,const char *name)
{
    char num[]="--";
    if (index>=0) {num[0]='0'+(index+1)/10; num[1]='0'+(index+1)%10;}
    lcd_rect(0,24,88,2,BLK);
    ft_box(0,26,88,num,index>=0?&FT_XL:&FT_NM,YEL,BLK,1);
    unsigned end=26+(index>=0?FT_XL.h:FT_NM.h);
    lcd_rect(0,end,88,LIVE_TOP-end,BLK);

    unsigned x=88,w=240-x;
    const op_font *f=&FT_NM;
    char first[17],second[17];
    unsigned used=0,cut=0;
    if (ft_width(f,name)>w) f=&FT_MD;
    for (;;) {
        used=cut=0;
        while (name[cut] && used+f->adv[ft_glyph(f,name[cut])]<=w)
            used+=f->adv[ft_glyph(f,name[cut++])];
        if (ft_width(f,name+cut)<=w || f==&FT_SM) break;
        f=&FT_SM;
    }
    memcpy(first,name,cut); first[cut]=0;
    unsigned n=0;
    while (name[cut]) second[n++]=name[cut++];
    second[n]=0;
    unsigned h=second[0] ? 2*f->h : f->h;
    unsigned y=24+(LIVE_TOP-24-h)/2;
    lcd_rect(x,24,w,y-24,BLK);
    ft_box(x,y,w,first,f,WHT,BLK,0);
    if (second[0]) ft_box(x,y+f->h,w,second,f,WHT,BLK,0);
    lcd_rect(x,y+h,w,LIVE_TOP-y-h,BLK);
}

static void live_tile(unsigned i,uint16_t color,int active)
{
    unsigned x=(i%2)*LIVE_TILE_W,y=LIVE_TOP+(i/2)*LIVE_TILE_H;
    unsigned edge=active?3:1, margin=2, inset=margin+edge;
    uint16_t bg=active ? color : 0x1082;
    unsigned luma=2*((bg>>11)&31)+3*((bg>>5)&63)+(bg&31);
    uint16_t fg=active ? (luma>112 ? BLK : WHT) : 0x8410;
    uint16_t border=active ? WHT : UI_CARD;
    unsigned w=LIVE_TILE_W,h=LIVE_TILE_H;
    lcd_rect(x,y,w,margin,BLK); lcd_rect(x,y+h-margin,w,margin,BLK);
    lcd_rect(x,y+margin,margin,h-2*margin,BLK); lcd_rect(x+w-margin,y+margin,margin,h-2*margin,BLK);
    lcd_rect(x+margin,y+margin,w-2*margin,edge,border);
    lcd_rect(x+margin,y+h-inset,w-2*margin,edge,border);
    lcd_rect(x+margin,y+inset,edge,h-2*inset,border);
    lcd_rect(x+w-inset,y+inset,edge,h-2*inset,border);
    x+=inset; y+=inset; w-=2*inset; h-=2*inset;
    unsigned pad=(h-FT_SM.h-FT_XL.h)/2;
    lcd_rect(x,y,w,pad,bg);
    ft_box(x,y+pad,w,"SCENE",&FT_SM,fg,bg,1);
    char number[]={(char)('1'+i),0};
    ft_box(x,y+pad+FT_SM.h,w,number,&FT_XL,fg,bg,1);
    lcd_rect(x,y+pad+FT_SM.h+FT_XL.h,w,h-pad-FT_SM.h-FT_XL.h,bg);
}

static void live_view(void)
{
    static int preset;
    static char previous[17];
    static unsigned valid, state[4];
    if (ui_screen!=LIVE_SCREEN) valid=0;
    ui_screen=LIVE_SCREEN;
    panel_dirty=back_paint_pending=0;
    char name[17];
    preset_name(&llp_edit,name);
    if (!(valid&16) || llp_active!=preset || memcmp(name,previous,sizeof name)) {
        memcpy(previous,name,sizeof previous); preset=llp_active; valid|=16;
        live_header(preset,*name ? name : preset>=0 ? "Untitled" : "Live chain");
        return;
    }
    for (unsigned i=0;i<4;++i) {
        int active=llp_active>=0 && llp_edit.scene==i;
        unsigned key=active ? 0x10000u | llp_edit.scene_color[i] : 0;
        if ((valid&(1u<<i)) && state[i]==key) continue;
        live_tile(i,llp_edit.scene_color[i],active);
        valid|=1u<<i; state[i]=key;
        break;
    }
}

static void play_view(unsigned volume,unsigned clip,unsigned faults)
{
    char name[17],value[16];
    preset_name(&llp_edit,name);
    preset_top(llp_active,*name ? name : llp_active>=0 ? "Untitled" : "Live chain");
    cell(1,0,150,"PRESETS",MEDIUM,YEL,BLK,FLAT);
    char scene[]="SCENE 1"; scene[6]+=llp_edit.scene;
    cell(1,1,90,llp_active>=0?scene:"",SMALL,UI_DIM,BLK,FLAT);
    chain_tiles(service>=FX_SERVICE ? fx_selected : FX_SLOTS,0);
    const char *focus=service>=FX_SERVICE ? slot_title(fx_selected) : panel_service_name();
    cell(4,0,176,focus,NAME,WHT,UI_CARD,FLAT);
    cell(4,1,64,service>=FX_SERVICE ? (fx_live.enabled&(1u<<fx_selected) ? "ON":"OFF") : "OPEN",MEDIUM,YEL,UI_CARD,FLAT);
    if (adaptive_warning || faults) line(5,adaptive_warning ? adaptive_reason : "DMA faults: see CPU",SMALL,YEL,BLK);
    else {
        memcpy(value,"VOL ",4); char *end=number(value+4,volume); memcpy(end,"%",2);
        cell(5,0,96,clip?"CLIP":value,SMALL,clip?RED:UI_DIM,BLK,FLAT);
        memcpy(value,"CPU ",4); end=number(value+4,cpu0_percent<0?0:cpu0_percent); memcpy(end,"%",2);
        cell(5,1,84,value,SMALL,UI_DIM,BLK,FLAT);
        cell(5,2,60,fx_live.parallel?"PAR":"SER",SMALL,UI_DIM,BLK,FLAT);
    }
}

static uint16_t module_color(const uint8_t name[20])
{
    char cat[21]={0};
    panel_category(name,cat);
    return category_color(cat);
}

static void chain_view(void)
{
    unsigned slot=chain_level==CH_DEST ? chain_choice : chain_cursor;
    cell(0,0,150,"CHAIN",NAME,WHT,BLK,FLAT);
    cell(0,1,90,fx_live.parallel?"Parallel":"Serial",MEDIUM,YEL,BLK,FLAT);
    char desc[32]="Signal order";
    if (slot<FX_SLOTS) {memcpy(desc,"Slot ",5); number(desc+5,slot+1);}
    int loaded=chain_level==CH_BLOCKS && slot<FX_SLOTS && fx_live.slot[slot];
    if (loaded) {
        int on=(fx_live.enabled>>slot)&1;
        cell(1,0,140,desc,MEDIUM,UI_DIM,BLK,FLAT);
        cell(1,1,100,on?"ON":"BYPASS",MEDIUM,on?YEL:UI_DIM,BLK,FLAT);
    } else line(1,desc,MEDIUM,UI_DIM,BLK);
    chain_tiles(slot,1);
    const char *label=chain_action_label();
    uint16_t bg=YEL;
    if (chain_level==CH_LIBRARY && library_choice(chain_choice)) {
        label=(const char *)library.entries[chain_choice].name;
        bg=module_color(library.entries[chain_choice].name);
    }
    else if (chain_level==CH_ROUTING) label=chain_choice?"Parallel":"Serial";
    else if ((chain_level==CH_BLOCKS || chain_level==CH_DEST) && slot<FX_SLOTS) label=chain_present(slot)?slot_title(slot):"+ ADD FX";
    if ((loaded || chain_level==CH_DEST) && slot<FX_SLOTS && fx_live.slot[slot]) bg=module_color(fx_live.slot[slot]->image+40);
    line(4,label,NAME,BLK,bg);
    line(5,chain_message ? chain_message : loaded ? "Tap: bypass  Hold: menu" : "PARA select   2xHOME back",SMALL,UI_DIM,BLK);
}

static void direct_view(void)
{
    int picker=direct_level==DIRECT_ADD || direct_level==DIRECT_REPLACE;
    const char *heading=direct_level==DIRECT_EMPTY ? "EMPTY" :
                        direct_level==DIRECT_MISSING ? "Missing LLFX" :
                        picker ? "LLFX Library" : "Manage FX";
    line(0,heading,NAME,WHT,BLK);
    const char *origin=direct_level==DIRECT_EMPTY || direct_level==DIRECT_ADD ? button_names[direct_key] : slot_title(direct_slot);
    line(1,origin,MEDIUM,UI_DIM,BLK);
    if (direct_level==DIRECT_MANAGE) {
        static const char *const actions[MANAGE_COUNT]={
            [MANAGE_REPLACE]="REPLACE FX", [MANAGE_REMOVE]="REMOVE FX", [MANAGE_BACK]="BACK"
        };
        for (unsigned i=0;i<MANAGE_COUNT;++i)
            line(2+i,actions[i],MEDIUM,i==direct_action?BLK:WHT,i==direct_action?YEL:UI_CARD);
    } else {
        const char *label=picker ? (direct_candidate(direct_choice) ? (const char *)library.entries[direct_choice].name : "No modules available") :
                          direct_level==DIRECT_EMPTY ? "+ ADD LLFX" : "Manage FX";
        uint16_t bg=direct_level==DIRECT_EMPTY ? category_color(direct_key ? button_names[direct_key] : "DRV") : YEL;
        if (picker && direct_candidate(direct_choice)) bg=module_color(library.entries[direct_choice].name);
        line(3,label,NAME,BLK,bg);
    }
    line(5,direct_message ? direct_message : "PARA select   2xHOME back",SMALL,UI_DIM,BLK);
}

static void edit_view(void)
{
    FxInstance *inst=fx_live.slot[fx_selected];
    unsigned total=inst->image[32];
    if (fx_field>total) fx_field=0;
    char cat[21]={0},val[18];
    panel_category(inst->image+40,cat);
    uint16_t color=category_color(cat);
    int on=!!(fx_live.enabled & (1u<<fx_selected));
    cell(0,0,160,slot_title(fx_selected),NAME,BLK,color,FLAT);
    cell(0,1,80,on?"FX: ON":"FX: OFF",MEDIUM,on?BLK:WHT,on?color:UI_CARD,TILE);
    cell(1,0,158,*cat ? cat : "Effect",MEDIUM,color,BLK,FLAT);
    memcpy(val,"Slot ",5);number(val+5,fx_selected+1);
    cell(1,1,82,val,SMALL,UI_DIM,BLK,FLAT);
    unsigned first=fx_field/3*3;
    for (unsigned i=0;i<3;++i) {
        unsigned k=first+i;
        if (k==total) {
            uint16_t bg=k==fx_field ? UI_CARD : BLK;
            cell(2+i,0,122,"Bypass",MEDIUM,k==fx_field?color:WHT,bg,FLAT);
            cell(2+i,1,118,on?"OFF":"ON",NAME,WHT,bg,FLAT);
            continue;
        }
        if (k>total) {line(2+i,"",SMALL,UI_DIM,BLK);continue;}
        unsigned v=fx_get(inst,k);
        FxControl range=fx_control(inst->image,k);
        const char *choice=fx_choice(inst->image,k,v);
        char *end=number(val,v);
        if (range.ms) memcpy(end," ms",4);
        int sel=k==fx_field;
        uint16_t bg=sel ? UI_CARD : BLK;
        uint16_t accent=sel && page==FX_EDIT ? YEL : color;
        cell(2+i,0,122,(const char *)fx_param(inst->image,k),MEDIUM,sel?color:WHT,bg,FLAT);
        target[2+i][0].bar=1+(range.max>range.min ? 110*(v-range.min)/(range.max-range.min) : 0);
        target[2+i][0].bar_color=accent;
        cell(2+i,1,118,choice?choice:val,NAME,sel && page==FX_EDIT ? YEL : WHT,bg,FLAT);
    }
    char *end=number(val,fx_field+1); *end++='/'; number(end,total+1);
    cell(5,0,165,page==FX_EDIT?"MOD + turn: coarse":"Hold PARA: manage",SMALL,UI_DIM,BLK,FLAT);
    cell(5,1,75,val,SMALL,color,BLK,FLAT);
}

static void presets_view(void)
{
    char buf[40];
    cell(0,0,169,"PRESETS",NAME,BLK,YEL,FLAT);
    if (llp_active>=0) number(buf,llp_active+1); else memcpy(buf,"--",3);
    cell(0,1,71,buf,NAME,BLK,YEL,FLAT);
    int bank=llp_editing && (llp_field==LLP_LOAD || llp_field==LLP_COPY);
    if (llp_editing) line(1,llp_labels[llp_field],MEDIUM,YEL,BLK);
    else {
        preset_name(&llp_edit,buf);
        cell(1,0,164,*buf ? buf : llp_active>=0 ? "Untitled" : "Live chain",MEDIUM,WHT,BLK,FLAT);
        memcpy(buf,"Scene A",8); buf[6]+=llp_edit.scene;
        cell(1,1,76,buf,SMALL,YEL,BLK,FLAT);
    }
    for (int i=0;i<3;++i) {
        unsigned r=2+i;
        int selected=i==1;
        const char *text="";
        if (!llp_editing) text=llp_labels[wrapped(llp_field,i-1,LLP_FIELDS)];
        else if (bank) {
            unsigned slot=wrapped(llp_value,i-1,LLP_SLOTS);
            buf[0]='0'+(slot+1)/10; buf[1]='0'+(slot+1)%10; buf[2]=0;
            uint16_t bg=selected ? UI_CARD : BLK;
            cell(r,0,48,buf,MEDIUM,slot==(unsigned)llp_active ? YEL : selected ? WHT : UI_DIM,bg,FLAT);
            const char *name=llp_groups[slot/8].name[slot%8];
            if (!llp_exists(slot)) name="Empty"; else if (!*name) name="Untitled";
            cell(r,1,192,name,selected?NAME:MEDIUM,selected?WHT:UI_DIM,bg,FLAT);
            continue;
        } else if (selected) {
            if (llp_field==LLP_NAME) {
                char *end=buf;
                for (unsigned j=name_at>6 ? name_at-6 : 0;j<FX_SLOTS;++j) {
                    if (j==name_at) *end++='[';
                    *end++=name_draft[j]?name_draft[j]:(j==name_at?'#':' ');
                    if (j==name_at) *end++=']';
                }
                *end=0;
            } else if (llp_field==LLP_SCENE || llp_field==LLP_COPY_SCENE) {
                memcpy(buf,"Scene A",8); buf[6]+=llp_value;
            } else number(buf,llp_value+(llp_field!=LLP_CC && llp_field!=LLP_BPM));
            text=llp_field==LLP_MIDI_BPM ? (llp_value?"ON":"OFF") : buf;
        }
        line(r,text,selected?NAME:MEDIUM,selected?BLK:UI_DIM,selected?YEL:BLK);
    }
    line(5,llp_message ? llp_message : bank ? (llp_field==LLP_LOAD ? "Turn: preset    Push: load" : "Turn: preset    Push: copy") :
         llp_editing && llp_field==LLP_NAME ? "PARA next    # ends name" : "PARA select   2xHOME back",SMALL,UI_DIM,BLK);
}

static void settings_view(void)
{
    int hub=page==SETTINGS_HUB, group=page==SETTINGS_GROUP, buttons=service==BUTTON_SERVICE;
    line(0,hub?"SETTINGS":group_names[setup_group],NAME,BLK,YEL);
    if (hub || page==SETTING_PICK) {
        for (unsigned r=1;r<5;++r) line(r,"",SMALL,UI_DIM,BLK);
    }
    if (hub) {
        for (unsigned i=0;i<2;++i)
            line(i+2,group_names[i],MEDIUM,i==setup_group?BLK:WHT,i==setup_group?YEL:UI_CARD);
    } else if (group) {
        line(1,"",SMALL,UI_DIM,BLK);
        for (int i=0;i<3;++i) line(2+i,setup_item(wrapped(setup_cursor,i-1,setup_count()))->name,
                                  i==1?NAME:MEDIUM,i==1?BLK:UI_DIM,i==1?YEL:BLK);
    } else if (page==SETTING_PICK) {
        const SetupItem *item=setup_item(setup_cursor);
        line(1,item->name,MEDIUM,WHT,BLK);
        char value[12]; number(value,llp_value+(item->field==LLP_CHANNEL));
        const char *text=item->service==ROUTE_SETTING ? (chain_choice?"Parallel":"Serial") :
                         item->field==LLP_MIDI_BPM ? (llp_value?"ON":"OFF") : value;
        line(3,text,NAME,BLK,YEL);
        if (llp_message) line(4,llp_message,SMALL,YEL,BLK);
    } else if (service==LOGO_SERVICE || service==DEFAULT_PAGE_SERVICE) {
        line(1,panel_service_name(),MEDIUM,YEL,BLK);
        int logo=service==LOGO_SERVICE;
        unsigned v=page==EDIT_VALUE ? pref_edit : logo ? logo_enabled : default_live;
        line(2,logo?"On next startup":"Startup page",MEDIUM,UI_DIM,BLK);
        line(3,logo ? (v?"ON":"OFF") : (v?"Live":"Main"),NAME,
             page==EDIT_VALUE?BLK:WHT,page==EDIT_VALUE?YEL:UI_CARD);
        line(4,pref_error?"Flash write failed":"",SMALL,YEL,BLK);
    } else {
        line(1,panel_service_name(),MEDIUM,YEL,BLK);
        line(2,buttons?button_names[button_index]:fields[field],MEDIUM,UI_DIM,BLK);
        const char *value;
        char buf[32];
        if (buttons) {
            int slot=page==EDIT_VALUE ? (int)button_target-1 : assigned_slot(button_index);
            if (slot<0) value="Unassigned";
            else {
                char *end=number(buf,slot+1); *end++=' ';
                const char *s=slot_title(slot);
                while ((*end++=*s++)) {}
                value=buf;
            }
        } else value=panel_value();
        line(3,value,NAME,page==EDIT_VALUE?BLK:WHT,page==EDIT_VALUE?YEL:UI_CARD);
        line(4,buttons?"Save bindings with preset":service==LATENCY_SERVICE?adaptive_reason:"",SMALL,UI_DIM,BLK);
    }
    line(5,(page==EDIT_VALUE || page==SETTING_PICK)?"PARA apply   2xHOME back":"PARA select   2xHOME back",SMALL,UI_DIM,BLK);
}

static int ui_graphic(unsigned position,unsigned clipped,unsigned faults,uint32_t now)
{
    static unsigned due;
    static uint32_t updated;
    if (page==PLAY && live_mode) {live_view(); return 1;}
    unsigned screen=page==PLAY ? 1 : page==CHAIN_VIEW ? 2 :
        (page==FX_VIEW || page==FX_EDIT) && fx_live.slot[fx_selected] ? 3 :
        page==LLP_VIEW ? 4 : page==SETTINGS || page==EDIT_VALUE || (page==SETTINGS_HUB || page==SETTINGS_GROUP || page==SETTING_PICK) ? 5 : page==DIRECT_VIEW ? 6 : 0;
    if (!screen) { back_paint_pending=0; return 0; }
    if (page!=back_paint_page) back_paint_pending=0;
    CpuStamp begin={0};
    if (back_paint_pending) begin=cpu_stamp();
    if (screen!=ui_screen || panel_dirty || now-updated>=100) {
        if (!ui_screen || ui_screen==LIVE_SCREEN) memset(glass,0,sizeof glass);
        if (screen!=ui_screen) next_row=0;
        memset(target,0,sizeof target);
        if (screen==1) play_view(position,clipped,faults);
        if (screen==2) chain_view();
        if (screen==3) edit_view();
        if (screen==4) presets_view();
        if (screen==5) settings_view();
        if (screen==6) direct_view();
        // Empty strips must overwrite the preceding screen as well.
        for (unsigned r=0;r<ROWS;++r)
            if (!target[r][0].width) line(r,"",SMALL,UI_DIM,BLK);
        ui_screen=screen; panel_dirty=0; due=ROWS; updated=now;
    }
    while (due) {
        unsigned r=next_row;
        next_row=(r+1)%ROWS;
        --due;
        if (!memcmp(glass[r],target[r],sizeof(UiRow))) continue;
        unsigned x=0,old_x=0;
        for (unsigned c=0;c<COLS && x<240;++c) {
            UiCell *want=&target[r][c], *old=&glass[r][c];
            unsigned previous_width=old->width;
            if (x!=old_x || memcmp(want,old,sizeof *old)) {
                if (x!=old_x) old->width=0;
                paint_cell(x,row_y[r],row_y[r+1]-row_y[r],want,old);
            }
            x+=want->width;
            old_x+=previous_width;
        }
        memcpy(glass[r],target[r],sizeof(UiRow));
        break; // give MIDI, panel scanning and the foreground worker a turn
    }
    if (back_paint_pending) {
        CpuStamp end=cpu_stamp();
        unsigned wall=end.tick-begin.tick, irq=end.interrupts-begin.interrupts;
        if (wall>irq && wall-irq>back_paint_ticks) back_paint_ticks=wall-irq;
        if (!due) back_paint_pending=0;
    }
    return 1;
}
