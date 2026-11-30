// SPDX-License-Identifier: GPL-3.0-only
// Exercise GLITSCHMASCHINE through the M8 Flash loader, editor and LLP path.
static int test_glitschmaschine_host(const char *path)
{
    unsigned n = read_file(path,fx_transfer,sizeof fx_transfer);
    assert(!fx_validate(fx_transfer,n));
    memset(nor,0xff,sizeof nor);
    store_supported = require_drained = 1;
    assert(!llp_boot() && !store_mount());
    assert(!store_change(fx_u32(fx_transfer+12),fx_transfer,n,0));
    assert(!fx_install(fx_transfer,n,0,0));
    mode_is(8);
    FxInstance *inst = fx_live.slot[0];
    char category[21];
    panel_category(inst->image+40,category);
    assert(!strcmp(category,"GLX") && category_color(category)==0x8fe0);
    const uint8_t fields[] = {1,2,1,23,0,72,36,24,15,92,54,1,35,112};
    assert(inst->image[32] == sizeof fields);
    assert(!strcmp(fx_choice(inst->image,3,23),"768 1/1D"));
    assert(!strcmp(fx_choice(inst->image,13,112),"+12 dB"));
    for (unsigned i=0; i<sizeof fields; ++i)
        assert(!editor_action(ED_PARAM,(uint8_t[]){0,i,fields[i],0},4));
    assert(!llp_set_bpm(73));
    assert(!llp_save(0,1) && !llp_scene(1));
    slot_set_buttons(&llp_edit.slot[0],0); // no hardware shortcut
    assert(assigned_slot(0)<0);
    panel_effect_open(0);
    panel_turn(1);
    keys_at(KEY_FX,0); keys_at(0,20);
    frame(20,50);
    assert(page==FX_VIEW && fx_field==1 && !fx_live.enabled && !strcmp(glass[0][1].text,"FX: OFF"));
    panel_push();
    keys_at(KEY_FX,40); keys_at(0,60);
    frame(60,50);
    assert(page==FX_EDIT && fx_field==1 && fx_live.enabled==1 && !strcmp(glass[0][1].text,"FX: ON"));
    chain_panel_open();
    keys_at(KEY_PUSH,100); keys_at(0,150);
    frame(160,50);
    assert(!fx_live.enabled && page==CHAIN_VIEW && !strcmp(glass[1][1].text,"BYPASS"));
    keys_at(KEY_PUSH,300); keys_at(0,350);
    frame(360,50);
    assert(fx_live.enabled==1 && !strcmp(glass[1][1].text,"ON"));
    keys_at(KEY_PUSH,500); keys_at(KEY_PUSH,1210); keys_at(0,1250);
    assert(chain_level==CH_ACTION && fx_live.enabled==1);
    chain_panel_back();
    keys_at(KEY_PUSH,1400); panel_turn(1); keys_at(0,1450);
    assert(fx_live.enabled==1 && chain_level==CH_BLOCKS);
    panel_turn(-1);
    keys_at(KEY_PUSH,1600); keys_at(0,1650);
    assert(!fx_live.enabled && !llp_save(0,0));
    assert(!llp_scene(0) && fx_live.enabled == 1);
    assert(!llp_save(0,0));
    assert(store_pause_audio() >= 0 && llp_boot());
    inst = fx_live.slot[0];
    assert(llp_packed(&llp_edit.slot[0]) && llfx_master_bpm(inst->value) == 73);
    for (unsigned i=0; i<sizeof fields; ++i) assert(fx_get(inst,i) == fields[i]);
    assert(fx_live.enabled == 1 && !llp_scene(1) && !fx_live.enabled);
    assert(!llp_scene(0) && fx_live.enabled == 1);
    puts("PASS GLITSCHMASCHINE in the M8 model: Flash install, DMA8, editor, preset recall, BPM and scenes");
    return 0;
}
