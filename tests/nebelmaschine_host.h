// SPDX-License-Identifier: GPL-3.0-only
// Actual M8 LCD renderer, NOR preset storage, audio graph and worker dispatcher.
static int test_nebelmaschine_host(char **files)
{
    unsigned n = read_file(files[1],fx_transfer,sizeof fx_transfer);
    assert(!fx_validate(fx_transfer,n));
    memset(nor,0xff,sizeof nor);
    store_supported = require_drained = 1;
    assert(!llp_boot() && !store_mount());
    assert(!store_change(fx_u32(fx_transfer+12),fx_transfer,n,0));
    assert(!fx_install(fx_transfer,n,0,0));
    FxInstance *inst = fx_live.slot[0];
    assert(inst && !wet.owner && inst->image[32] == 23);
    assert(!strcmp(slot_title(0),"NEBELMASCHINE"));
    char category[21];
    panel_category(inst->image+40,category);
    assert(!strcmp(category,"SFX"));
    MicroRecord old={.id=0x4e45424c,.schema=0xfe3e231f,.count=23};
    memcpy(old.values,inst->value,16);
    fx_put(inst->image,inst->value,1,127);
    assert(!micro_apply(inst,&old) && fx_get(inst,1)==70);
    MicroRecord an24;
    assert(!micro_row(inst,3,&an24) && !strcmp(an24.name,"AN-24"));
    assert(!micro_apply(inst,&an24) && fx_get(inst,1)==125);
    assert(!micro_apply(inst,&old));

    panel_effect_open(0);
    unsigned settings[23];
    for (unsigned field=0; field<23; ++field) {
        assert(page == FX_VIEW && fx_field == field);
        unsigned before = fx_get(inst,field);
        panel_push();
        panel_turn(1);
        frame(500+field*100,50);
        assert(page == FX_EDIT && fx_get(inst,field) == before+1);
        assert(!strcmp(glass[2][0].text,(const char *)fx_param(inst->image,field)));
        const char *choice = fx_choice(inst->image,field,before+1);
        if (choice) assert(!strcmp(glass[3][0].text,choice));
        panel_push();
        panel_turn(1);
        settings[field] = before+1;
    }
    // A wide parameter at a non-byte offset through the web editor, plus
    // MIDI learn on field 22 (encoded index skips the bypass control).
    assert(!editor_action(ED_PARAM,(uint8_t[]){0,7,0xd2,4},4));
    settings[7] = 1234;
    llp_learn(0,23);
    llp_midi(0x0037b00b);
    llp_midi(0x7f37b00b);
    settings[22] = 31;
    assert(fx_get(inst,22) == 31 && fx_get(inst,7) == 1234);
    assert(!llp_set_bpm(73) && !llp_save(0,1));
    assert(store_pause_audio() >= 0 && llp_boot());
    inst = fx_live.slot[0];
    for (unsigned i=0; i<23; ++i) assert(fx_get(inst,i)==settings[i]);
    assert(llfx_master_bpm(inst->value)==73);

    // A snapshot encoded with the previously published P4 descriptor.
    LlpPreset legacy=llp_edit;
    static const uint8_t old_controls[]={0xfa, 0x18, 0x65, 0xd8, 0x03, 0x00, 0x96, 0xa0, 0x87, 0xc7, 0x30, 0x19, 0xa5, 0xa7, 0xeb, 0xef};
    static const uint16_t migrated[]={250, 70, 50, 24, 15, 0, 0, 300, 8, 15, 0, 0, 1, 7, 6, 12, 50, 20, 61, 58, 26, 18, 29};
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
    // A claimed switch keeps the preset. Only a short Live release advances a scene.
    live_mode=1;
    unsigned scene=llp_edit.scene, preset=llp_active, start_count=opens, stop_count=closes;
    unsigned now=6000;
    for (unsigned foot=0; foot<1; ++foot) {
        unsigned key=foot==LLFX_FOOT_UP ? FOOT_UP : FOOT_DOWN;
        fx_put(inst->image,inst->value,12,1);
        for (unsigned mode=0; mode<2; ++mode) {
            fx_put(inst->image,inst->value,11,mode);
            uint8_t presses=llfx_foot_presses(inst->value,foot);
            for (unsigned tap=0; tap<3; ++tap) {
                live_mode=tap!=0; // exercise both preset and scene navigation
                keys_at(key,now);
                keys_at(key,now+=tap==2 ? 1200 : 30);
                assert(llfx_foot_held(inst->value,foot));
                keys_at(0,++now);
                assert(!llfx_foot_held(inst->value,foot));
                assert(llfx_foot_presses(inst->value,foot)==(uint8_t)(++presses));
                if (tap==1) {
                    assert(llp_edit.scene==(scene+1)%4);
                    assert(!llp_scene(scene));
                }
                assert(llp_edit.scene==scene && llp_active==(int)preset && fx_live.enabled==1);
                assert(page!=TUNER && opens==start_count && closes==stop_count);
                now+=30;
            }
        }
    }
    fx_put(inst->image,inst->value,12,0);
    // With Hold disabled the right switch navigates. A staggered chord
    // withdraws the provisional left press and enters the tuner only once.
    uint8_t left=llfx_foot_presses(inst->value,LLFX_FOOT_DOWN);
    keys_at(FOOT_DOWN,++now); keys_at(FEET,now+=30); keys_at(FEET,now+=750);
    assert(page==TUNER && llfx_foot_presses(inst->value,LLFX_FOOT_DOWN)==left);
    keys_at(FOOT_UP,++now); keys_at(0,++now);
    keys_at(FOOT_UP,++now); keys_at(0,now+=50);
    assert(page!=TUNER && llp_edit.scene==scene);
    live_mode=1;
    keys_at(FOOT_UP,++now); keys_at(0,now+=50);
    assert(llp_edit.scene==(scene+1)%4);
    assert(!llp_scene(scene));
    pitch_bytes = read_file(files[2],pitch_image,sizeof pitch_image);
    assert(!fx_install(pitch_image,pitch_bytes,1,0));
    static uint8_t ir[LIR_MAX], cab[16000];
    n = read_file(files[4],ir,sizeof ir);
    assert(!persist_ir(ir,n,17));
    n = read_file(files[3],cab,sizeof cab);
    assert(!fx_install(cab,n,2,0));
    schwarzloch_size = read_file(files[5],schwarzloch_file,sizeof schwarzloch_file);
    assert(!fx_install(schwarzloch_file,schwarzloch_size,3,0));
    fx_put(inst->image,inst->value,0,1000);
    fx_put(inst->image,inst->value,1,100);
    fx_put(inst->image,inst->value,10,0);
    fx_put(inst->image,inst->value,21,0);
    fx_put(pitch_image,fx_live.slot[1]->value,0,75);
    fx_put(cab,fx_live.slot[2]->value,3,1);
    split_service();
    assert(wet.owner==fx_live.slot[3] && wet.owner->process==schwarzloch_process);
    assert(fx_live.enabled==15 && spl.long_on && spl.state);
    for (unsigned size=8; size<=16; size*=2) {
        assert(!set_latency(size==8 ? DMA48_8 : DMA48_16,80));
        mode_is(size);
        Master unity = {.gain=GAIN_ONE,.position=50};
        unsigned faults=dma.stats->faults, misses=wet.misses, waits=foreground_waits;
        unsigned jobs=completed;
        no_events=1;
        for (unsigned t=0; t<48000; t+=size) {
            int32_t in[32], out[32];
            for (unsigned j=0; j<2*size; ++j) in[j] = ((int)((t+j)%71)-35)*24000;
            m3_transfer(&unity,in,out,2*size);
            run_job();
        }
        assert(completed>jobs && faults==dma.stats->faults && misses==wet.misses && waits==foreground_waits);
        no_events=0;
        next_event=clock_ticks+period;
        usb_dma_trial(size,48000,LOAD_IN|LOAD_OUT,1);
        assert(spl.long_on && !spl.late_phases);
    }
    puts("PASS NEBEL: LCD edits for 23 fields, Flash preset recall, MIDI learn, BPM and web editor");
    puts("PASS POLY PITCH, long CAB IR, NEBEL and SCHWARZLOCH in the DMA8/16 USB duplex model");
    return 0;
}
