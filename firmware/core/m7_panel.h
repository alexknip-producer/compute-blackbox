// SPDX-License-Identifier: GPL-3.0-only
static const char *const llp_labels[LLP_MENU_COUNT]={"Load preset","Scene","Save preset","New preset","New from chain","Copy to","Copy scene to","Name preset"};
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
    if (llp_editing && llp_field==LLP_MIDI_BPM) {llp_value^=1; return;}
    if (llp_editing && llp_field==LLP_BPM) {
        int value=(int)llp_value+step*(shifted?10:1);
        llp_value=value<LLFX_MIN_BPM ? LLFX_MIN_BPM : value>LLFX_MAX_BPM ? LLFX_MAX_BPM : value;
        return;
    }
    if (!llp_editing) llp_field=wrapped(llp_field,step,LLP_MENU_COUNT);
    else {
        unsigned count=(llp_field==LLP_SCENE || llp_field==LLP_COPY_SCENE) ? 4 : llp_field==LLP_CHANNEL ? 16 : llp_field==LLP_CC ? 128 : LLP_SLOTS;
        if (shifted && count >= 10) step *= 10;
        llp_value=wrapped(llp_value,step,count);
    }
}

static const char *module_result(unsigned rc)
{
    switch (rc) {
    case FX_OK: return "OK";
    case FX_FORMAT: return "Invalid LLFX file";
    case FX_ABI: return "LLFX incompatible";
    case FX_BOUNDS: return "Invalid slot or bounds";
    case FX_CRC: return "Checksum mismatch";
    case FX_ORDER: return "Slot or library changed";
    case FX_MODE: return adaptive_warning ? adaptive_reason : "Audio mode rejected";
    case FX_FULL: return "Flash storage full";
    case FX_IO: return "Flash I/O error";
    case FX_DAMAGED: return "Damaged module";
    case FX_STATE_RAM: return "Insufficient state RAM";
    case FX_CODE_RAM: return "Insufficient code RAM";
    case FX_INSTANCES: return "No free FX instances";
    case FX_SLOT_USED: return "Slot already occupied";
    case FX_PARALLEL: return "Parallel: slots 1-2";
    case FX_NOT_INSTALLED: return "Module missing/changed";
    case FX_AUDIO_BUSY: return "Audio did not stop";
    default: return "Unknown load error";
    }
}

static void llp_panel_result(unsigned rc)
{
    llp_message=rc==FX_OK ? "OK" : rc==FX_ORDER ? "Check preset slot" :
                rc==FX_FULL ? "Preset bank full" : module_result(rc);
    panel_dirty=1;
}

static unsigned llp_panel_push(void)
{
    unsigned rc=FX_OK;
    if (llp_field==LLP_NAME) {
        if (!llp_editing) {
            preset_name(&llp_edit,name_draft);
            name_at=0; llp_editing=1; llp_message=0;
        } else if (!name_draft[name_at] || name_at+1==FX_SLOTS) {
            unsigned length=name_at+!!name_draft[name_at];
            rc=rename_preset((const uint8_t *)name_draft,length);
            llp_panel_result(rc);
            llp_editing=0;
        } else ++name_at;
        return rc;
    }
    if (llp_field==LLP_NEW_EMPTY || llp_field==LLP_NEW) {
        unsigned dest=0;
        while (dest<LLP_SLOTS && llp_exists(dest)) ++dest;
        if (dest==LLP_SLOTS) rc=FX_FULL;
        else if (llp_field==LLP_NEW_EMPTY) rc=llp_load(dest,1);
        else rc=llp_save(dest,1);
    } else if (llp_field==LLP_SAVE) rc=llp_active<0 ? FX_ORDER : llp_save(llp_active,0);
    else if (!llp_editing) {
        llp_editing=1;
        llp_message=0;
        llp_value=(llp_field==LLP_SCENE || llp_field==LLP_COPY_SCENE) ? llp_edit.scene : llp_field==LLP_CHANNEL ? llp_edit.channel :
                  llp_field==LLP_MIDI_BPM ? midi_bpm_on : llp_field==LLP_BPM ? preset_bpm : llp_field==LLP_CC ? llp_edit.scene_cc : llp_active<0 ? 0 : (unsigned)llp_active;
        return rc;
    } else {
        llp_editing=0;
        if (llp_field==LLP_LOAD) rc=llp_apply(llp_value);
        if (llp_field==LLP_COPY) rc=llp_active<0 ? FX_ORDER : llp_save(llp_value,0);
        if (llp_field==LLP_SCENE) rc=llp_scene(llp_value);
        if (llp_field==LLP_MIDI_BPM) rc=llp_set_midi_bpm(llp_value);
        if (llp_field==LLP_BPM) rc=llp_set_bpm(llp_value);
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
    return rc;
}

enum { LOGO_OFF_MARKER=0x46464f4c, LIVE_LOGO_ON=0x4c495601, LIVE_LOGO_OFF=0x4c495600 };
_Static_assert(PANEL_PREFS_HI<=0xa3000,"panel preferences must fit below VM");
static int prefs_read(uint32_t *word);
static int prefs_write(uint32_t word);

enum { PANEL_PREFS_TAG=0x43540000 };

static void prefs_load(void)
{
    uint32_t word;
    if (!store_supported || prefs_read(&word)) word=UINT32_MAX;
    logo_enabled=word!=LOGO_OFF_MARKER && word!=LIVE_LOGO_OFF;
    default_live=word==LIVE_LOGO_ON || word==LIVE_LOGO_OFF;
    unsigned offset=(word&255u)>>2;
    tuner.reference_offset=0;
    if ((word&0xffffff00u)==PANEL_PREFS_TAG && offset<=TUNE_A4_MAX-TUNE_A4_MIN) {
        logo_enabled=word&1;
        default_live=(word>>1)&1;
        tuner.reference_offset=(int)offset+TUNE_A4_MIN-TUNE_A4_DEFAULT;
    }
    saved_reference_offset=tuner.reference_offset;
    live_mode=default_live;
}

static int prefs_save(unsigned logo, unsigned live)
{
    int mode=llp_pause();
    if (mode==-2) return -1;
    uint32_t word;
    uint32_t desired=PANEL_PREFS_TAG | ((TUNE_A4_DEFAULT+tuner.reference_offset-TUNE_A4_MIN)<<2) | (live<<1) | logo;
    int rc=prefs_write(desired) || prefs_read(&word) || word!=desired;
    if (!rc) {logo_enabled=logo; default_live=live; saved_reference_offset=tuner.reference_offset;}
    store_resume_audio(mode);
    return rc;
}

// Batch encoder detents into one global Flash write, or flush on leaving the tuner.
static void tuner_prefs_service(void)
{
    if (page==TUNER && fm1_ticks()-tuner_adjusted_at<1000000u*FM1_TICKS_PER_US) return;
    if (prefs_save(logo_enabled,default_live)) {
        tuner.reference_offset=saved_reference_offset;
        adaptive_notice("Tuner save failed");
        panel_dirty=1;
    }
}

static void preset_step(int step)
{
    unsigned slot=llp_active<0 ? (step>0 ? LLP_SLOTS-1 : 0) : (unsigned)llp_active;
    for (unsigned n=0;n<LLP_SLOTS;++n) {
        slot=wrapped(slot,step,LLP_SLOTS);
        if (llp_exists(slot)) {
            if ((int)slot!=llp_active) {
                unsigned rc=llp_apply(slot);
                if (rc) adaptive_notice(module_result(rc));
                else if (page!=CHAIN_VIEW) {panel_home(); service=CHAIN_SERVICE;}
                else chain_panel_open();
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
            end=number(text,llp_value+(llp_field!=LLP_CC && llp_field!=LLP_BPM));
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
        value=llp_field==LLP_MIDI_BPM ? (llp_value?"ON":"OFF") : text;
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
    return i<STORE_SLOTS && store_ready && library.entries[i].id && !library.entries[i].kind && !store_damaged[i];
}

static void chain_panel_open(void)
{
    page=CHAIN_VIEW;
    live_mode=0;
    chain_level=CH_BLOCKS;
    chain_cursor=fx_live.parallel && fx_selected>=2 ? 0 : fx_selected;
    chain_message=0;
}

static void panel_default_page(void)
{
    panel_home();
    live_mode=default_live;
    service=CHAIN_SERVICE;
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
        rc=chain_move(chain_cursor,chain_choice);
        if (!rc) fx_selected=chain_cursor=chain_choice;
        break;
    case CH_ROUTING: rc=chain_route(chain_choice); break;
    }
    if (page==CHAIN_VIEW) {
        chain_level=CH_BLOCKS;
        chain_message=module_result(rc);
    }
}

// A loaded tile owns the PARA gesture until release. Other tiles and menus
// keep their immediate push action. Cancel if navigation changes the target.
static int chain_para_gesture(unsigned down,unsigned up,unsigned keys,uint32_t ticks)
{
    static FxInstance *pressed;
    static unsigned slot;
    static int preset;
    static uint32_t since;
    int browsing=page==CHAIN_VIEW && chain_level==CH_BLOCKS;
    if (down & KEY_PUSH) {
        if (!browsing || chain_cursor>=FX_SLOTS || !fx_live.slot[chain_cursor]) return 0;
        slot=chain_cursor;
        pressed=fx_live.slot[slot];
        preset=llp_active;
        since=ticks;
    }
    if (!pressed) return 0;
    if (!browsing || chain_cursor!=slot || fx_live.slot[slot]!=pressed || llp_active!=preset) {
        pressed=0;
    } else if ((keys & KEY_PUSH || up & KEY_PUSH) && ticks-since>=700000u*FM1_TICKS_PER_US) {
        pressed=0;
        chain_panel_push();
        panel_dirty=1;
    } else if (up & KEY_PUSH) {
        pressed=0;
        unsigned rc=fx_toggle(slot);
        chain_message=rc ? module_result(rc) : 0;
        panel_dirty=1;
    }
    return 1;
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

// Single-value entries open their value picker directly; composite entries
// (Gate and button bindings) retain their field selector.
static void setup_open_item(void)
{
    const SetupItem *item=setup_item(setup_cursor);
    llp_message=0;
    if (item->service==LLP_SETTING || item->service==ROUTE_SETTING) {
        page=SETTING_PICK;
        if (item->service==LLP_SETTING) {
            llp_field=item->field; llp_editing=0; llp_panel_push();
        } else chain_choice=fx_live.parallel;
        return;
    }
    service=item->service;
    field=item->field;
    switch (service) {
    case LATENCY_SERVICE:
        latency_edit=latency_index(); limit_edit=dsp_limit; page=EDIT_VALUE; break;
    case USB_SERVICE: page=EDIT_VALUE; break;
    case LOGO_SERVICE: case DEFAULT_PAGE_SERVICE:
        pref_edit=service==LOGO_SERVICE ? logo_enabled : default_live;
        pref_error=0; page=EDIT_VALUE; break;
    case TUNER_SERVICE: panel_open_tuner(); break;
    case CPU_SERVICE: page=CPU_VIEW; break;
    default: page=SETTINGS; break;
    }
}

static void setup_pick_turn(int step,int shifted)
{
    if (setup_item(setup_cursor)->service==ROUTE_SETTING) chain_choice^=1;
    else llp_panel_turn(step,shifted);
    llp_message=0;
}

static void setup_pick_apply(void)
{
    if (setup_item(setup_cursor)->service==ROUTE_SETTING) {
        unsigned rc=chain_route(chain_choice);
        if (rc) {llp_panel_result(rc); return;}
    } else {
        if (llp_panel_push()) {
            llp_editing=1;
            return;
        }
    }
    page=SETTINGS_GROUP;
}

static void direct_back(void);

static void chain_panel_back(void)
{
    if (page==DIRECT_VIEW) direct_back();
    else if (page==SETTING_PICK) {llp_editing=0; page=SETTINGS_GROUP; panel_dirty=1;}
    else if (page==SETTINGS_GROUP) {page=SETTINGS_HUB; service=SETUP_SERVICE; panel_dirty=1;}
    else if (page==EDIT_VALUE) {
        page=in_setup && service!=GATE_SERVICE && service!=BUTTON_SERVICE ? SETTINGS_GROUP : SETTINGS;
        panel_dirty=1;
    }
    else if (in_setup && (page==SETTINGS || page==CPU_VIEW || page==TUNER)) {
        panel_home(); in_setup=1; page=SETTINGS_GROUP; service=SETUP_SERVICE;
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

static int assigned_slot(unsigned key)
{
    for (unsigned i=0;i<FX_SLOTS;++i)
        if (chain_present(i) && (slot_buttons(&llp_edit.slot[i]) & (1u<<key))) return i;
    return -1;
}
// Hardware shortcuts are LLP bindings. Browsing another copy is only a view.
enum { DIRECT_EMPTY, DIRECT_MISSING, DIRECT_MANAGE, DIRECT_ADD, DIRECT_REPLACE };
enum { MANAGE_REPLACE, MANAGE_REMOVE, MANAGE_BACK, MANAGE_COUNT };
static unsigned direct_level, direct_slot, direct_choice, direct_action;
static unsigned direct_id, direct_revision;
static const char *direct_message;

static void panel_slots_moved(unsigned from,unsigned to)
{
    chain_cursor=moved_slot(chain_cursor,from,to);
    if (page==DIRECT_VIEW) direct_slot=moved_slot(direct_slot,from,to);
    if (button_target) button_target=1+moved_slot(button_target-1,from,to);
    panel_dirty=1;
}

static unsigned slot_id(unsigned slot)
{
    return fx_live.slot[slot] ? fx_u32(fx_live.slot[slot]->image+12) : llp_edit.slot[slot].id;
}

static void direct_page(unsigned level)
{
    direct_level=level;
    direct_message=0;
    page=DIRECT_VIEW;
    panel_dirty=1;
}

static void panel_shortcut(unsigned key)
{
    if (page==TUNER) panel_home();
    direct_key=key;
    fx_from_chain=in_setup=0;
    int slot=assigned_slot(key);
    if (slot<0) {direct_page(DIRECT_EMPTY); return;}
    if (!fx_live.slot[slot]) {
        direct_slot=slot;
        direct_id=slot_id(slot);
        direct_page(DIRECT_MISSING);
        return;
    }
    panel_effect_open(slot);
    direct_key=key;
    fx_from_chain=0;
}

// A key can also own the displayed copy reached by holding that key.
static int shortcut_targets_selected(unsigned key)
{
    int anchor=assigned_slot(key);
    return (unsigned)anchor==fx_selected ||
        (direct_key==key && anchor>=0 && fx_live.slot[anchor] && slot_id(anchor)==slot_id(fx_selected));
}

static void shortcut_tap(unsigned key)
{
    if ((page==FX_VIEW || page==FX_EDIT) && fx_live.slot[fx_selected] &&
        shortcut_targets_selected(key)) {
        fx_toggle(fx_selected);
        panel_dirty=1;
    } else panel_shortcut(key);
}

static void shortcut_hold(unsigned key)
{
    if ((page==PLAY || page==CHAIN_VIEW) && !key) {
        panel_home(); in_setup=1; setup_group=PRESET_GROUP; setup_cursor=1; // Smart Gate in Preset Settings
        service=GATE_SERVICE; field=GATE_ON; page=SETTINGS;
        return;
    }
    if ((page!=FX_VIEW && page!=FX_EDIT) || !fx_live.slot[fx_selected]) return;
    if (!shortcut_targets_selected(key)) return;
    for (unsigned n=1;n<FX_SLOTS;++n) {
        unsigned slot=(fx_selected+n)%FX_SLOTS;
        if ((fx_live.enabled & (1u<<slot)) && fx_live.slot[slot] && slot_id(slot)==slot_id(fx_selected)) {
            panel_effect_open(slot);
            direct_key=key;
            return;
        }
    }
}

static void direct_manage(void)
{
    if (!fx_live.slot[fx_selected]) {panel_home(); return;}
    direct_slot=fx_selected;
    direct_id=slot_id(direct_slot);
    direct_action=MANAGE_REPLACE;
    direct_page(DIRECT_MANAGE);
}

static int direct_candidate(unsigned i)
{
    return i<STORE_SLOTS && library_choice(i) &&
        (direct_level==DIRECT_ADD || library.entries[i].id!=direct_id || !fx_live.slot[direct_slot]);
}

static void direct_library(unsigned level)
{
    direct_page(level);
    direct_revision=library.revision;
    direct_choice=0;
    while (direct_choice<STORE_SLOTS && !direct_candidate(direct_choice)) ++direct_choice;
    if (direct_choice==STORE_SLOTS) direct_message="No modules available";
}

static void direct_turn(int step)
{
    if (direct_level==DIRECT_MANAGE) {
        direct_action=wrapped(direct_action,step,MANAGE_COUNT);
        return;
    }
    if ((direct_level!=DIRECT_ADD && direct_level!=DIRECT_REPLACE) || direct_choice>=STORE_SLOTS) return;
    if (direct_revision!=library.revision) {direct_library(direct_level); return;}
    for (unsigned i=0;i<STORE_SLOTS;++i) {
        direct_choice=wrapped(direct_choice,step,STORE_SLOTS);
        if (direct_candidate(direct_choice)) break;
    }
    direct_message=0;
}

static void direct_back(void)
{
    if (direct_level==DIRECT_ADD) direct_page(DIRECT_EMPTY);
    else if (direct_level==DIRECT_REPLACE) direct_page(DIRECT_MANAGE);
    else if (direct_level==DIRECT_MANAGE && chain_present(direct_slot) && slot_id(direct_slot)==direct_id) {
        if (fx_live.slot[direct_slot]) {
            unsigned chain=fx_from_chain,key=direct_key;
            panel_effect_open(direct_slot);
            fx_from_chain=chain; direct_key=key;
        } else direct_page(DIRECT_MISSING);
    } else panel_home();
}

static void direct_push(void)
{
    if (direct_level==DIRECT_EMPTY) {direct_library(DIRECT_ADD); return;}
    if (direct_level!=DIRECT_ADD && (!chain_present(direct_slot) || slot_id(direct_slot)!=direct_id)) {
        panel_home(); return;
    }
    if (direct_level==DIRECT_MISSING) {direct_action=MANAGE_REPLACE; direct_page(DIRECT_MANAGE); return;}
    unsigned rc;
    if (direct_level==DIRECT_MANAGE) {
        if (direct_action==MANAGE_BACK) {direct_back(); return;}
        if (direct_action==MANAGE_REPLACE) {direct_library(DIRECT_REPLACE); return;}
        rc=chain_remove(direct_slot);
        if (!rc) {
            if (fx_from_chain) chain_panel_open();
            else if (direct_key<BUTTON_NONE) panel_shortcut(direct_key);
            else panel_home();
        }
    } else {
        if (direct_revision!=library.revision) {direct_library(direct_level); return;}
        if (!direct_candidate(direct_choice)) return;
        if (direct_level==DIRECT_ADD) {
            if (assigned_slot(direct_key)>=0) {panel_shortcut(direct_key); return;}
            unsigned end=fx_live.parallel ? 2 : FX_SLOTS;
            unsigned i=0;
            while (i<end && chain_present(i)) ++i;
            if (i==end) {direct_message="Chain full"; return;}
            unsigned key=direct_key;
            rc=chain_add(direct_choice,i);
            if (!rc) {
                direct_key=key;
                slot_set_buttons(&llp_edit.slot[i],1u<<key);
            }
        } else {
            // Stage before publishing. Retain the slot's four scene states and
            // hardware bindings. Parameter mappings belong to the old module.
            const StoreEntry *e=&library.entries[direct_choice];
            int on=((fx_live.slot[direct_slot] ? fx_live.enabled : llp_edit.enabled[llp_edit.scene])>>direct_slot)&1;
            unsigned chain=fx_from_chain,key=direct_key;
            fx_upload.id=0;
            rc=store_activate_enabled(e->id,e->generation,direct_slot,fx_live.parallel,on);
            if (!rc) {
                fx_from_chain=chain; direct_key=key;
                llp_missing &= ~(1u<<direct_slot);
                for (unsigned i=0;i<8;++i) {
                    LlpMapping *m=&llp_edit.midi[i];
                    if (m->slot==direct_slot && m->control!=LLP_BYPASS_CONTROL) m->used=0;
                }
                if (llp_learn_slot==direct_slot) llp_learning=0;
                llp_capture(&llp_edit);
            }
        }
    }
    if (rc) direct_message=module_result(rc);
    panel_dirty=1;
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
        if (!chain_present(i)) continue;
        unsigned mask=slot_buttons(&llp_edit.slot[i]) & ~(1u<<button_index);
        if (i+1==button_target) mask|=1u<<button_index;
        else if (!slot_has_binding(&llp_edit.slot[i]) &&
                 (button_target || !fx_live.slot[i] || llp_category_button(fx_live.slot[i])!=button_index)) continue;
        slot_set_buttons(&llp_edit.slot[i],mask);
    }
    page=SETTINGS;
}
