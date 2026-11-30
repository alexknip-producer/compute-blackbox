// SPDX-License-Identifier: GPL-3.0-only
static void llp_power_cuts(void)
{
    uint8_t snapshot[LLP_HI-LLP_LO];
    memcpy(snapshot,nor+LLP_LO,sizeof snapshot);
    unsigned slot=llp_bank.selected;
    LlpPreset old=llp_bank.preset[slot], next=old;
    next.slot[0].parameter[0]=old.slot[0].parameter[0]+1;
    unsigned scene=(old.scene+1)%4;
    for (unsigned cursor=0;cursor<2;++cursor) {
        unsigned before=mutations;
        assert(!llp_write(slot,scene,cursor ? NULL : &next));
        unsigned commands=mutations-before;
        for (unsigned j=1;j<=commands;++j) {
            for (fraction=0;fraction<=3;++fraction) {
                memcpy(nor+LLP_LO,snapshot,sizeof snapshot);
                assert(!llp_mount());
                cut_at=mutations+j;
                assert(llp_write(slot,scene,cursor ? NULL : &next)==FX_IO);
                cut_at=0;
                assert(!llp_mount());
                LlpPreset actual=llp_bank.preset[slot];
                LlpPreset expected=cursor ? old : next;
                expected.scene=scene;
                assert(!memcmp(&actual,&expected,sizeof actual) || !memcmp(&actual,&old,sizeof actual));
            }
        }
        memcpy(nor+LLP_LO,snapshot,sizeof snapshot);
        assert(!llp_mount());
    }
    fraction=0;
    for (unsigned i=0;i<80;++i) assert(!llp_write(slot,i%4,NULL));
    assert(!llp_mount() && llp_bank.preset[slot].scene==3);
}

static int test_presets(unsigned k)
{
    memset(nor,0xff,sizeof nor);
    store_supported=1;
    assert(!llp_boot() && !llp_bank.used);
    uint8_t kentaur[8192];
    assert(k<=sizeof kentaur);
    memcpy(kentaur,fx_transfer,k);
    assert(!store_mount());
    assert(!store_change(fx_u32(kentaur+12),kentaur,k,0));
    assert(!store_change(fx_u32(delay_file+12),delay_file,delay_size,0));
    assert(!fx_install(kentaur,k,0,0));
    assert(!fx_install(kentaur,k,1,0));
    assert(!fx_install(delay_file,delay_size,2,0));
    FxInstance *a=fx_live.slot[0], *b=fx_live.slot[1], *delay=fx_live.slot[2];
    assert(a!=b && a->state!=b->state && a->image==b->image);
    fx_put(a->image,a->value,0,17);
    fx_put(b->image,b->value,0,67);
    fx_put(delay->image,delay->value,0,777);
    gate.threshold=4; gate.enabled=1;
    assert(!set_latency(DMA48_16,77));
    page=PLAY; service=PRESET_SERVICE; panel_push();
    assert(page==LLP_VIEW);
    for (unsigned i=0;i<LLP_NEW;++i) panel_turn(1);
    panel_push();
    assert(llp_active==0 && llp_bank.used==1);
    assert(!llp_scene(1));
    assert(!fx_toggle(0) && !fx_toggle(2));
    assert(wet.owner==delay && !wet.active);
    assert(!llp_scene(2));
    assert(!fx_toggle(1));
    assert(!llp_scene(3));
    assert(!fx_toggle(0) && !fx_toggle(1));
    llp_edit.channel=2;
    llp_learn(1,0);
    llp_midi(0x0037b20b);
    llp_midi(0x7f37b20b);
    assert(fx_get(b,0)==fx_control(b->image,0).max);
    assert(!llp_save(0,0));
    uint16_t masks[]={7,2,5,4};
    assert(!memcmp(llp_bank.preset[0].enabled,masks,sizeof masks));
    llp_midi(0x0050b20b);
    assert(llp_edit.scene==0 && fx_live.enabled==7 && wet.owner==delay);
    for (unsigned j=0;j<4;++j) {
        llp_panel_foot(1);
        assert(fx_live.enabled==masks[llp_edit.scene]);
        assert(fx_live.slot[0]==a && fx_live.slot[1]==b && fx_live.slot[2]==delay);
    }
    assert(!llp_save(1,0) && llp_bank.selected==1 && llp_bank.used==3);
    llp_field=LLP_COPY_SCENE;
    llp_panel_push();
    llp_panel_turn(1);
    llp_panel_push();
    assert(llp_edit.scene==0 && llp_edit.enabled[1]==llp_edit.enabled[0]);
    assert(!fx_toggle(1) && !llp_save(1,0));
    llp_midi(0x0000c20c);
    assert(llp_active==0 && fx_live.enabled==7);
    assert(!llp_scene(1));
    fail_open=1;
    assert(llp_scene(2)==FX_MODE);
    assert(llp_edit.scene==1 && llp_bank.preset[0].scene==1 && running);
    assert(store_pause_audio()>=0);
    llp_power_cuts();
    unsigned index=0;
    while (library.entries[index].id!=fx_u32(delay_file+12)) ++index;
    assert(!store_change(fx_u32(delay_file+12),0,0,library.entries[index].generation));
    fx_live=(FxSetup){.enabled=0};
    guitar_route=(EffectRoute){0};
    memset(&wet,0,sizeof wet);
    memset(&llp_edit,0,sizeof llp_edit);
    llp_active=-1; llp_missing=0; gate=(SmartGate){0};
    assert(llp_boot() && llp_active==0 && llp_edit.scene==3);
    assert(fixed_mode==DMA48_16 && dsp_limit==77 && gate.enabled && gate.threshold==4);
    assert(fx_live.slot[0] && fx_live.slot[1] && !fx_live.slot[2] && llp_missing==4);
    assert(fx_get(fx_live.slot[0],0)==17 && llp_edit.midi[0].cc==55);
    assert(!llp_save(0,0));
    assert(llp_bank.preset[0].slot[2].parameter[0]==777 && llp_bank.preset[0].enabled[3]==4);
    int mode=store_pause_audio();
    assert(!store_change(fx_u32(delay_file+12),delay_file,delay_size,0));
    store_resume_audio(mode);
    assert(!llp_apply(0,4,0) && !llp_missing && fx_live.enabled==4);
    assert(fx_get(fx_live.slot[2],0)==777);
    // Capture a transient and switch to an all-bypassed scene before its echo.
    // Foreground mute/start and the scene route both operate on the real lane.
    delay=fx_live.slot[2];
    fx_put(delay->image,delay->value,0,20);
    fx_put(delay->image,delay->value,2,100);
    Master unity={.gain=GAIN_ONE};
    int32_t signal[16]={0}, output[16];
    for (unsigned i=0;i<32;++i) {
        signal[0]=i==4 ? 4000000 : 0;
        m3_transfer(&unity,signal,output,16);
        run_job();
    }
    llp_edit.enabled[2]=0;
    assert(!llp_scene(2) && !fx_live.enabled && !wet.active && wet.owner==fx_live.slot[2]);
    unsigned heard=0;
    for (unsigned i=0;i<600;++i) {
        m3_transfer(&unity,signal,output,16);
        for (unsigned j=0;j<16;++j) if (output[j]>100 || output[j]<-100) ++heard;
        run_job();
    }
    assert(heard);
    uint8_t request[11+sizeof(LlpFile)]={LLP_INFO,1}, file[sizeof(LlpFile)], out[128];
    unsigned n=0, base=llp_bank.generation;
    assert(!llp_exchange(request,7,out,&n) && n==7 && out[4]==3);
    request[0]=LLP_READ;
    memcpy(request+7,&base,4);
    for (unsigned offset=0;offset<sizeof file;offset+=n) {
        request[11]=offset; request[12]=offset>>8;
        assert(!llp_exchange(request,13,out,&n) && n && n<=128);
        memcpy(file+offset,out,n);
    }
    request[0]=LLP_PUT; request[5]=4;
    memcpy(request+11,file,sizeof file);
    assert(!llp_exchange(request,sizeof request,out,&n) && llp_bank.selected==0 && llp_bank.used==19);
    unsigned writes=mutations;
    assert(!llp_exchange(request,sizeof request,out,&n) && mutations==writes);
    request[5]=5;
    assert(llp_exchange(request,sizeof request,out,&n)==FX_ORDER);
    request[20]^=1;
    assert(llp_exchange(request,sizeof request,out,&n)==FX_FORMAT);
    puts("PASS LLP1 export/import, CRC, stale write and retry");
    puts("PASS LLP boot, duplicate instances, four bypass masks, wet tail ownership, MIDI learn/PC, panel, copy, failed activation, missing/reinstalled LLFX and torn NOR commits");
    return 0;
}
