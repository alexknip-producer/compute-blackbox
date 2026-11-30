// SPDX-License-Identifier: GPL-3.0-only
enum { LLP_LOAD, LLP_SCENE, LLP_SAVE, LLP_NEW, LLP_COPY, LLP_CHANNEL, LLP_CC, LLP_COPY_SCENE, LLP_FIELDS };
static const char *const llp_labels[]={"Load preset","Scene","Save preset","New from chain","Copy to","MIDI channel","Scene CC","Copy scene to"};
static unsigned llp_field, llp_value, llp_editing;
static const char *llp_message;

static void llp_panel_open(void)
{
    page=LLP_VIEW;
    llp_field=llp_editing=0;
    llp_message=0;
}

static void llp_panel_turn(int step, int shifted)
{
    llp_message=0;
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
        if (llp_field==LLP_LOAD) rc=llp_apply(llp_value,4,0);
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
        if (llp_missing) memcpy(end,"  missing LLFX",15);
    }
    panel_line(69,text);
    panel_line(96,llp_labels[llp_field]);
    const char *value=llp_message ? llp_message : "Push PARA";
    if (llp_editing) {
        if (llp_field==LLP_SCENE || llp_field==LLP_COPY_SCENE) { text[0]='A'+llp_value; text[1]=0; }
        else {
            end=number(text,llp_value+(llp_field!=LLP_CC));
            if (llp_field==LLP_LOAD || llp_field==LLP_COPY)
                memcpy(end,llp_exists(llp_value) ? " used" : " free",6);
        }
        value=text;
    }
    panel_line(120,value);
    panel_line(196,"Feet: scene A-D");
}
