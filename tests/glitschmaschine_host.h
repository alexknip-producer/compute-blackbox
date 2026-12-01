// SPDX-License-Identifier: GPL-3.0-only
// Exercise GLITSCHMASCHINE through the M8 Flash loader, editor and LLP path.
static int test_glitschmaschine_host(char **paths)
{
    unsigned n = read_file(paths[1],fx_transfer,sizeof fx_transfer);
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
    assert(!strcmp(category,"SFX") && category_color(category)==0xfb1a);
    const uint8_t fields[] = {1,1,3,23,0,72,36,24,15,92,54,1,35,112,1};
    assert(inst->image[32] == sizeof fields);
    assert(!strcmp(fx_choice(inst->image,3,23),"768 1/1D"));
    assert(!strcmp(fx_choice(inst->image,13,112),"+12 dB"));
    for (unsigned i=0; i<sizeof fields; ++i)
        assert(!editor_action(ED_PARAM,(uint8_t[]){0,i,fields[i],0},4));
    assert(!llp_set_bpm(73));
    assert(!llp_save(0,1) && !llp_scene(1));
    slot_set_buttons(&llp_edit.slot[0],1u); // FX toggles its bound module
    assert(assigned_slot(0)==0);
    panel_effect_open(0);
    panel_turn(1);
    keys_at(KEY_FX,0); keys_at(0,20); keys_at(0,290);
    frame(20,50);
    assert(page==FX_VIEW && fx_field==1 && !fx_live.enabled && !strcmp(glass[1][2].text,"BYP"));
    panel_push();
    keys_at(KEY_FX,300); keys_at(0,340); keys_at(0,610);
    frame(60,50);
    assert(page==FX_EDIT && fx_field==1 && fx_live.enabled==1 && !strcmp(glass[1][2].text,"ON"));
    chain_panel_open();
    keys_at(KEY_PUSH,100); keys_at(0,150);
    frame(160,50);
    assert(!fx_live.enabled && page==CHAIN_VIEW && strstr(glass[1][1].text," BYP"));
    keys_at(KEY_PUSH,300); keys_at(0,350);
    frame(360,50);
    assert(fx_live.enabled==1 && strstr(glass[1][1].text," ON"));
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
    // A snapshot encoded with the previously published P4 descriptor.
    LlpPreset legacy=llp_edit;
    static const uint8_t old_controls[]={0x00, 0x01, 0x01, 0x11, 0x07, 0x00, 0x00, 0x28, 0x00, 0x00, 0x00, 0x00, 0x64, 0x64, 0x00, 0x00};
    static const uint16_t migrated[]={0, 1, 6, 17, 7, 0, 0, 40, 0, 0, 0, 0, 100, 100, 0};
    memcpy(legacy.slot[0].parameter,old_controls,sizeof old_controls);
    legacy.slot[0].reserved[0]='P';
    int previous_mode=store_pause_audio();
    assert(previous_mode>=0 && !llp_write(1,legacy.scene,&legacy) && store_resume_audio(previous_mode));
    assert(!llp_apply(1));
    inst=fx_live.slot[0];
    for (unsigned k=0;k<inst->image[32];++k) assert(fx_get(inst,k)==migrated[k]);
    assert(!llp_save(1,0) && llp_edit.slot[0].reserved[0]=='N');
    assert(!llp_apply(1) && !llp_apply(0));
    inst=fx_live.slot[0];
    assert(fx_live.enabled == 1 && !llp_scene(1) && !fx_live.enabled);
    assert(!llp_scene(0) && fx_live.enabled == 1);
    panel_home(); live_mode=1;
    keys_at(FOOT_UP,2000);
    assert(inst->claimed_contacts && inst->value[LLFX_FOOT_HELD]);
    keys_at(0,2299);
    assert(llp_edit.scene==1 && !fx_live.enabled && !inst->value[LLFX_FOOT_HELD]);
    keys_at(FOOT_DOWN,2400); keys_at(0,2450);
    assert(llp_edit.scene==0 && fx_live.enabled);
    keys_at(FOOT_UP,2500); keys_at(0,2800);
    assert(llp_edit.scene==0 && !inst->value[LLFX_FOOT_HELD]);
    keys_at(FOOT_DOWN,2900); keys_at(0,2940);
    assert(llp_edit.scene==3);
    keys_at(FOOT_UP,3000); keys_at(0,3040);
    assert(llp_edit.scene==0 && !inst->value[LLFX_FOOT_HELD]);
    live_mode=0;
    amp_size=read_file(paths[2],amp_file,sizeof amp_file);
    assert(!fx_install(amp_file,amp_size,1,0) && fx_live.slot[1]->process==ritmik_process);
    static uint8_t ir[LIR_MAX],cab[16000];
    unsigned ir_size=read_file(paths[4],ir,sizeof ir);
    assert(!persist_ir(ir,ir_size,11));
    n=read_file(paths[3],cab,sizeof cab);
    assert(!fx_install(cab,n,2,0));
    FxInstance *cabinet=fx_live.slot[2];
    assert(cabinet->head && cabinet->tail);
    fx_put(cabinet->image,cabinet->value,3,1);
    split_service();
    assert(spl.long_on && spl.state && fx_live.enabled==7);
    mode_is(8);
    Master unity={.gain=GAIN_ONE,.position=50};
    int32_t audio[16],output[16];
    unsigned faults=dma.stats->faults, jobs=completed;
    int audible=0;
    for (unsigned i=0;i<1024;++i) {
        for (unsigned j=0;j<16;++j) audio[j]=((i+j)&31)*3000;
        m3_transfer(&unity,audio,output,16);
        run_job();
        for (unsigned j=0;j<16;++j) audible |= output[j];
    }
    assert(audible && completed>jobs && dma.stats->faults==faults && spl.long_on);
    mode_is(8);
    // Force an actual state-allocation rejection through the panel's Add path.
    // The existing three-device route must survive the failed addition.
    unsigned slot=3;
    while (fx_room(&fx_live,fx_state_bytes(inst->image),1)) {
        assert(!fx_install(inst->image,fx_u32(inst->image+8),slot++,0));
    }
    chain_panel_open();
    chain_cursor=slot;
    chain_level=CH_LIBRARY;
    add_menu_open();
    chain_choice=0;
    while (chain_choice<STORE_SLOTS && library.entries[chain_choice].id!=fx_u32(inst->image+12)) ++chain_choice;
    assert(chain_choice<STORE_SLOTS);
    add_category=chain_choice; picking_category=0;
    chain_panel_push();
    assert(!fx_live.slot[slot] && !strcmp(chain_message,"Insufficient state RAM"));
    assert(fx_live.slot[0]==inst && fx_live.slot[2]==cabinet);
    puts("PASS GLITSCHMASCHINE + RITMIK AMP + long CAB, DMA8 and panel RAM rejection");
    puts("PASS GLITSCHMASCHINE in the M8 model: Flash install, DMA8, editor, preset recall, BPM and scenes");
    return 0;
}
