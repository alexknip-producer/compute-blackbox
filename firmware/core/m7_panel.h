// SPDX-License-Identifier: GPL-3.0-only
enum { LLP_LOAD, LLP_SCENE, LLP_SAVE, LLP_NEW, LLP_COPY, LLP_CHANNEL, LLP_CC, LLP_COPY_SCENE, LLP_NAME, LLP_FIELDS };
static const char *const llp_labels[]={"Load preset","Scene","Save preset","New from chain","Copy to","MIDI channel","Scene CC","Copy scene to","Name preset"};
static unsigned llp_field, llp_value, llp_editing;
static const char *llp_message;
static char name_draft[FX_SLOTS+1];
static unsigned name_at;
static const char letters[]=" ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.";

static void llp_panel_open(void)
{
    page=LLP_VIEW;
    llp_field=llp_editing=0;
    llp_message=0;
}

static void llp_panel_turn(int step, int shifted)
{
    llp_message=0;
    if (llp_editing && llp_field==LLP_NAME) {
        unsigned i=0;
        while (letters[i] && letters[i]!=name_draft[name_at]) ++i;
        unsigned n=sizeof letters;
        i=(i+n+step*(shifted ? 10 : 1))%n;
        name_draft[name_at]=letters[i];
        return;
    }
    if (!llp_editing) llp_field=wrapped(llp_field,step,LLP_FIELDS);
    else {
        unsigned count=(llp_field==LLP_SCENE || llp_field==LLP_COPY_SCENE) ? 4 : llp_field==LLP_CHANNEL ? 16 : llp_field==LLP_CC ? 128 : LLP_SLOTS;
        if (shifted && count >= 10) step *= 10;
        llp_value=wrapped(llp_value,step,count);
    }
}

static void llp_panel_result(unsigned rc)
{
    llp_message=rc==FX_OK ? "OK" : rc==FX_ORDER ? "Check preset slot" :
                rc==FX_FULL ? "Preset bank full" : rc==FX_IO ? "Flash error" : "Route unavailable";
    panel_dirty=1;
}

static void llp_panel_push(void)
{
    unsigned rc=FX_OK;
    if (llp_field==LLP_NAME) {
        if (!llp_editing) {
            preset_name(&llp_edit,name_draft);
            name_at=0; llp_editing=1; llp_message=0;
        } else if (!name_draft[name_at] || name_at+1==FX_SLOTS) {
            unsigned length=name_at+!!name_draft[name_at];
            llp_panel_result(rename_preset((const uint8_t *)name_draft,length));
            llp_editing=0;
        } else ++name_at;
        return;
    }
    if (llp_field==LLP_NEW) {
        unsigned dest=0;
        while (dest<LLP_SLOTS && llp_exists(dest)) ++dest;
        rc=dest==LLP_SLOTS ? FX_FULL : llp_save(dest,1);
    } else if (llp_field==LLP_SAVE) rc=llp_active<0 ? FX_ORDER : llp_save(llp_active,0);
    else if (!llp_editing) {
        llp_editing=1;
        llp_message=0;
        llp_value=(llp_field==LLP_SCENE || llp_field==LLP_COPY_SCENE) ? llp_edit.scene : llp_field==LLP_CHANNEL ? llp_edit.channel :
                  llp_field==LLP_CC ? llp_edit.scene_cc : llp_active<0 ? 0 : (unsigned)llp_active;
        return;
    } else {
        llp_editing=0;
        if (llp_field==LLP_LOAD) rc=llp_apply(llp_value);
        if (llp_field==LLP_COPY) rc=llp_active<0 ? FX_ORDER : llp_save(llp_value,0);
        if (llp_field==LLP_SCENE) rc=llp_scene(llp_value);
        if (llp_field==LLP_CHANNEL) llp_edit.channel=llp_value;
        if (llp_field==LLP_CC) {
            for (unsigned i=0;i<8;++i)
                if (llp_edit.midi[i].used && llp_edit.midi[i].cc==llp_value) rc=FX_ORDER;
            if (!rc) llp_edit.scene_cc=llp_value;
        }
        if (llp_field==LLP_COPY_SCENE) {
            if (llp_active<0) rc=FX_ORDER;
            else {
                llp_capture(&llp_edit);
                llp_edit.enabled[llp_value]=llp_edit.enabled[llp_edit.scene];
            }
        }
    }
    llp_panel_result(rc);
}

enum { LOGO_OFF_MARKER=0x46464f4c };
_Static_assert(PANEL_PREFS_HI<=0xa3000,"panel preferences must fit below VM");
static int logo_read(uint32_t *word);
static int logo_write(int enabled);

static void logo_load(void)
{
    uint32_t word;
    logo_enabled=!store_supported || logo_read(&word) || word!=LOGO_OFF_MARKER;
}

static int logo_save(unsigned enabled)
{
    int mode=llp_pause();
    if (mode==-2) return -1;
    uint32_t word;
    int rc=logo_write(enabled) || logo_read(&word) || word!=(enabled ? UINT32_MAX : LOGO_OFF_MARKER);
    if (!rc) logo_enabled=enabled;
    store_resume_audio(mode);
    return rc;
}

static void preset_step(int step)
{
    unsigned slot=llp_active<0 ? (step>0 ? LLP_SLOTS-1 : 0) : (unsigned)llp_active;
    for (unsigned n=0;n<LLP_SLOTS;++n) {
        slot=wrapped(slot,step,LLP_SLOTS);
        if (llp_exists(slot)) {
            if ((int)slot!=llp_active) {
                unsigned rc=llp_apply(slot);
                if (rc) adaptive_notice("Preset unavailable");
                else {panel_home(); service=CHAIN_SERVICE;}
            }
            break;
        }
    }
    panel_dirty=1;
}

static int llp_active_for_feet(void) { return llp_active>=0; }

static void llp_panel_foot(int step)
{
    llp_editing=0;
    llp_panel_result(llp_scene(wrapped(llp_edit.scene,step,4)));
}

static void llp_panel_draw(void)
{
    char text[32]="Preset ";
    char *end=text+7;
    if (llp_active<0) memcpy(end,"--",3);
    else {
        end=number(end,llp_active+1);
        *end++=' '; *end++='A'+llp_edit.scene; *end=0;
        *end++=' ';
        preset_name(&llp_edit,end);
        if (!*end && llp_missing) memcpy(end,"missing LLFX",13);
    }
    panel_line(47,text);
    panel_line(69,llp_labels[llp_field]);
    const char *value=llp_message ? llp_message : "Push PARA";
    if (llp_editing) {
        if (llp_field==LLP_NAME) {
            end=number(text,name_at+1);
            *end++=' '; *end++='['; *end++=name_draft[name_at] ? name_draft[name_at] : '#'; *end++=']'; *end++=' ';
            memcpy(end,name_draft,name_at); end[name_at]=0;
        } else if (llp_field==LLP_SCENE || llp_field==LLP_COPY_SCENE) { text[0]='A'+llp_value; text[1]=0; }
        else {
            end=number(text,llp_value+(llp_field!=LLP_CC));
            if (llp_field==LLP_LOAD || llp_field==LLP_COPY)
                {
                    *end++=' ';
                    if (llp_exists(llp_value)) {
                        const char *name=llp_groups[llp_value/8].name[llp_value%8];
                        if (*name) memcpy(end,name,FX_SLOTS+1);
                        else memcpy(end,"Untitled",9);
                    }
                    else memcpy(end,"free",5);
                }
        }
        value=text;
    }
    panel_line(96,value);
    panel_line(196,llp_editing && llp_field==LLP_NAME ? "# ends name" : "Feet: scene A-D");
}

enum { CH_PARAMS, CH_BYPASS, CH_MOVE, CH_REMOVE, CH_ACTIONS };
enum { CH_BLOCKS, CH_ACTION, CH_LIBRARY, CH_DEST, CH_ROUTING };
enum { CH_ROUTE_ITEM=FX_SLOTS };
static const char *const chain_actions[]={"Parameters","Toggle bypass","Move to slot","Remove from chain"};
static unsigned chain_level, chain_cursor, chain_field, chain_choice;
static const char *chain_message;

static int chain_present(unsigned slot)
{
    return fx_live.slot[slot] || ((llp_missing>>slot)&1);
}

static int library_choice(unsigned i)
{
    return store_ready && library.entries[i].id && !library.entries[i].kind && !store_damaged[i];
}

static void chain_panel_open(void)
{
    page=CHAIN_VIEW;
    chain_level=CH_BLOCKS;
    chain_cursor=fx_live.parallel && fx_selected>=2 ? 0 : fx_selected;
    chain_message=0;
}

static void chain_panel_turn(int step)
{
    chain_message=0;
    switch (chain_level) {
    case CH_BLOCKS:
        do chain_cursor=wrapped(chain_cursor,step,FX_SLOTS+1);
        while (fx_live.parallel && chain_cursor>=2 && chain_cursor!=CH_ROUTE_ITEM);
        if (chain_cursor<FX_SLOTS && fx_live.slot[chain_cursor]) fx_selected=chain_cursor;
        break;
    case CH_ACTION:
        do chain_field=wrapped(chain_field,step,CH_ACTIONS);
        while (!fx_live.slot[chain_cursor] && chain_field<CH_MOVE);
        break;
    case CH_LIBRARY:
        for (unsigned i=0;i<STORE_SLOTS;++i) {
            chain_choice=wrapped(chain_choice,step,STORE_SLOTS);
            if (library_choice(chain_choice)) break;
        }
        break;
    case CH_DEST: chain_choice=wrapped(chain_choice,step,fx_live.parallel?2:FX_SLOTS); break;
    case CH_ROUTING: chain_choice^=1; break;
    }
}

static void chain_panel_push(void)
{
    unsigned rc=FX_ORDER;
    chain_message=0;
    switch (chain_level) {
    case CH_BLOCKS:
        if (chain_cursor<FX_SLOTS && !chain_present(chain_cursor)) {
            chain_choice=0;
            while (chain_choice<STORE_SLOTS && !library_choice(chain_choice)) ++chain_choice;
            if (chain_choice==STORE_SLOTS) chain_message="Library empty";
            else chain_level=CH_LIBRARY;
        } else if (chain_cursor==CH_ROUTE_ITEM) {
            chain_choice=fx_live.parallel;
            chain_level=CH_ROUTING;
        } else if (chain_present(chain_cursor)) {
            chain_field=fx_live.slot[chain_cursor] ? CH_PARAMS : CH_MOVE;
            chain_level=CH_ACTION;
        } else chain_panel_open();
        return;
    case CH_ACTION:
        if (chain_field==CH_PARAMS && fx_live.slot[chain_cursor]) {
            panel_effect_open(chain_cursor);
            return;
        }
        if (chain_field==CH_MOVE) {
            chain_choice=chain_cursor;
            chain_level=CH_DEST;
            return;
        }
        if (chain_field==CH_BYPASS && fx_live.slot[chain_cursor]) rc=fx_toggle(chain_cursor);
        if (chain_field==CH_REMOVE) rc=chain_remove(chain_cursor);
        break;
    case CH_LIBRARY: if (library_choice(chain_choice)) rc=chain_add(chain_choice,chain_cursor); break;
    case CH_DEST:
        rc=chain_swap(chain_cursor,chain_choice);
        if (!rc) fx_selected=chain_cursor=chain_choice;
        break;
    case CH_ROUTING: rc=chain_route(chain_choice); break;
    }
    if (page==CHAIN_VIEW) {
        chain_level=CH_BLOCKS;
        chain_message=!rc ? "OK" : rc==FX_FULL ? "Chain full" : "Unavailable";
    }
}

static const char *chain_action_label(void)
{
    if (chain_level==CH_LIBRARY) return "Add from library";
    if (chain_level==CH_ROUTING || chain_cursor==CH_ROUTE_ITEM) return "Routing";
    if (chain_level==CH_DEST) return "Move to slot";
    return chain_level==CH_ACTION ? chain_actions[chain_field] : "Select block";
}

static void chain_panel_draw(void)
{
    panel_line(69,"CHAIN");
    panel_line(96,chain_action_label());
    panel_line(196,chain_message ? chain_message : "PARA select  HOME back");
}

static void chain_panel_back(void)
{
    if (page==EDIT_VALUE) { page=SETTINGS; panel_dirty=1; }
    else if (in_setup && (page==SETTINGS || page==CPU_VIEW || page==TUNER)) {
        panel_home(); in_setup=1; page=SETTINGS_HUB; service=SETUP_SERVICE;
    } else if (page==LLP_VIEW && llp_editing) { llp_editing=0; panel_dirty=1; }
    else if (page==CHAIN_VIEW && chain_level!=CH_BLOCKS) {
        chain_level=chain_level==CH_DEST ? CH_ACTION : CH_BLOCKS;
        chain_message=0;
        panel_dirty=1;
    } else if ((page==FX_VIEW || page==FX_EDIT) && fx_from_chain) {
        chain_panel_open();
        panel_dirty=1;
    } else if (page==PLAY) {
        llp_panel_open();
        panel_dirty=1;
    } else panel_home();
}

// The SDK stores a NUL-terminated category after the module name. Older
// modules can leave the remaining bytes empty or use all of them.
static void panel_category(const FxInstance *inst,char category[21])
{
    unsigned i=0,n=0;
    const uint8_t *name=inst->image+40;
    while (i<20 && name[i]) ++i;
    for (++i;i<20 && name[i]>=32 && name[i]<=126;++i) category[n++]=name[i];
    category[n]=0;
}

static int assigned_slot(unsigned key)
{
    for (unsigned i=0;i<FX_SLOTS;++i)
        if (chain_present(i) && (slot_buttons(&llp_edit.slot[i]) & (1u<<key))) return i;
    return -1;
}
static int shortcut_slot(unsigned key)
{
    int slot=assigned_slot(key);
    if (slot>=0) return slot;
    for (unsigned i=0;i<FX_SLOTS;++i) if (fx_live.slot[i]) {
        char cat[21]={0};
        panel_category(fx_live.slot[i],cat);
        unsigned group=!memcmp(cat,"DEL",3) ? 3 : 0;
        for (unsigned k=1;k<6;++k) if (!memcmp(cat,button_names[k],3)) group=k;
        if (group==key) return i;
    }
    return -1;
}

static void panel_shortcut(unsigned key)
{
    if (page==TUNER) { panel_home(); return; }
    int slot=shortcut_slot(key);
    if (slot<0) {
        if (!key) panel_gate_toggle();
        return;
    }
    if (!fx_live.slot[slot]) { chain_panel_open(); chain_cursor=slot; panel_dirty=1; return; }
    if ((page==FX_VIEW || page==FX_EDIT) && fx_selected==(unsigned)slot) {
        fx_toggle(slot);
        panel_dirty=1;
    } else panel_effect_open(slot);
}

static void button_assign_turn(int step)
{
    if (page==SETTINGS) button_index=wrapped(button_index,step,6);
    else do button_target=wrapped(button_target,step,FX_SLOTS+1);
         while (button_target && !chain_present(button_target-1));
}

static void button_assign_push(void)
{
    if (page==PLAY) { page=SETTINGS; return; }
    if (page==SETTINGS) {
        button_target=assigned_slot(button_index)+1;
        page=EDIT_VALUE;
        return;
    }
    for (unsigned i=0;i<FX_SLOTS;++i) {
        unsigned mask=slot_buttons(&llp_edit.slot[i]) & ~(1u<<button_index);
        if (i+1==button_target && chain_present(i)) mask|=1u<<button_index;
        slot_set_buttons(&llp_edit.slot[i],mask);
    }
    page=SETTINGS;
}
