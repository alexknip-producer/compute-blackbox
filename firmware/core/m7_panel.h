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

enum { CH_ADD, CH_PARAMS, CH_BYPASS, CH_MOVE, CH_REMOVE, CH_ROUTE, CH_ACTIONS };
static const char *const chain_labels[]={"Add from library","Parameters","Bypass","Swap positions","Remove from chain","Routing"};
static unsigned chain_field, chain_level, chain_choice, chain_from;
static const char *chain_message;
static int chain_choice_ok(unsigned i)
{
    if (chain_field==CH_ADD) return store_ready && !library.entries[i].kind && library.entries[i].id && !store_damaged[i];
    if (chain_field==CH_ROUTE || chain_level==2) return 1;
    return fx_live.slot[i] || ((chain_field==CH_REMOVE || chain_field==CH_MOVE) && (llp_missing>>i&1));
}

static void chain_panel_open(void)
{
    page=CHAIN_VIEW; chain_level=chain_field=0; chain_message=0;
}

static void chain_panel_turn(int step)
{
    chain_message=0;
    if (!chain_level) { chain_field=wrapped(chain_field,step,CH_ACTIONS); return; }
    unsigned n=chain_field==CH_ADD ? STORE_SLOTS : chain_field==CH_ROUTE ? 2 : FX_SLOTS;
    for (unsigned i=0; i<n; ++i) {
        chain_choice=wrapped(chain_choice,step,n);
        if (chain_choice_ok(chain_choice)) return;
    }
}

static void chain_panel_push(void)
{
    if (!chain_level) {
        chain_level=1; chain_message=0;
        chain_choice=chain_field==CH_ROUTE ? fx_live.parallel : 0;
        if (!chain_choice_ok(chain_choice)) chain_panel_turn(1);
        if (!chain_choice_ok(chain_choice)) {
            chain_level=0;
            chain_message=chain_field==CH_ADD ? "Library empty" : "Chain empty";
        }
        return;
    }
    if (chain_field==CH_MOVE && chain_level==1) {
        chain_from=chain_choice;
        chain_level=2;
        return;
    }
    unsigned rc=FX_ORDER;
    if (chain_choice_ok(chain_choice)) switch (chain_field) {
    case CH_ADD: rc=chain_add(chain_choice); break;
    case CH_PARAMS: panel_effect_open(chain_choice); rc=FX_OK; break;
    case CH_BYPASS: rc=fx_toggle(chain_choice); break;
    case CH_MOVE: rc=chain_swap(chain_from,chain_choice); break;
    case CH_REMOVE: rc=chain_remove(chain_choice); break;
    case CH_ROUTE: rc=chain_route(chain_choice); break;
    }
    chain_level=0;
    chain_message=rc==FX_OK ? "OK" : rc==FX_FULL ? "Chain full" : "Unavailable";
}

static void chain_panel_draw(void)
{
    char line[32];
    const char *value=chain_message ? chain_message : "Push PARA";
    if (chain_level) {
        if (chain_field==CH_ROUTE) value=chain_choice ? "Parallel" : "Serial";
        else if (chain_field==CH_ADD) value=(const char *)library.entries[chain_choice].name;
        else {
            char *end=number(line,chain_choice+1);
            *end++=' ';
            if (fx_live.slot[chain_choice]) memcpy(end,fx_live.slot[chain_choice]->image+40,20);
            else if (llp_missing>>chain_choice&1) memcpy(end,"Missing",8);
            else memcpy(end,"Empty",6);
            value=line;
        }
    }
    panel_line(69,chain_level==2 ? "Swap with slot" : chain_labels[chain_field]);
    panel_line(96,value);
    panel_line(196,"PARA: select   HOME: exit");
}
