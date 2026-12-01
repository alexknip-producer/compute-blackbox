// SPDX-License-Identifier: GPL-3.0-only
// Run the packaged schema through the firmware's controls, NOR and LLP transport.
static void ps_edit(unsigned field,unsigned value)
{
    assert(!editor_action(ED_PARAM,(uint8_t[]){0,field,value,value>>8},4));
}

static int test_pitsch_host(const char *path)
{
    unsigned n=read_file(path,fx_transfer,sizeof fx_transfer);
    memset(nor,0xff,sizeof nor);
    store_supported=require_drained=1;
    assert(!llp_boot() && !store_mount() && !fx_validate(fx_transfer,n));
    assert(!store_change(fx_u32(fx_transfer+12),fx_transfer,n,0));
    assert(!fx_install(fx_transfer,n,0,0));
    mode_is(8);
    FxInstance *inst=fx_live.slot[0];
    assert(fx_pitsch(inst) && master_bpm==120 && fx_get(inst,PS_SYNC)==5);
    ps_edit(PS_RETRIG,1);
    Master unity={.gain=GAIN_ONE,.position=50};
    for (unsigned frames=8;frames<=16;frames+=8) {
        fx_input_attack(NULL,0,0); // begin with a rearmed detector
        int32_t in[32]={0}, out[32]={0};
        in[2*(frames-2)+1]=0xf00000; // negative 24-bit right-only input
        m3_transfer(&unity,in,out,frames*2);
        assert(inst->value[LLFX_INPUT_ATTACK]==frames-1);
        memset(in,0,sizeof in);
        m3_transfer(&unity,in,out,frames*2);
        assert(inst->value[LLFX_INPUT_ATTACK]==255);
    }
    panel_effect_open(0);
    edit_view();
    assert(!strcmp(target[0][0].text,"PITSCHMASCHINE") && target[0][0].shape==FX_TITLE);
    assert(ft_width(&FT_SM,target[0][0].text)<=target[0][0].width-12u);
    fx_clock_snapshot(inst);
    assert(llfx_sync_frames(inst->value,0)==6000.f);
    assert(ps_order(inst,0)==PS_MODE && ps_order(inst,1)==PS_ALGORITHM);
    assert(!ps_visible(inst,PS_FALL) && fx_view_control(inst,PS_MOMENTARY).max==1);
    ps_edit(PS_MODE,0); ps_edit(PS_MOMENTARY,2);
    assert(ps_visible(inst,PS_FALL) && ps_visible(inst,PS_GLISS_TIME));
    assert(!fx_foot(LLFX_FOOT_UP,FX_FOOT_PRESS) && llfx_foot_held(inst->value,LLFX_FOOT_UP));
    fx_foot(LLFX_FOOT_UP,FX_FOOT_RELEASE);
    assert(!llfx_foot_held(inst->value,LLFX_FOOT_UP));
    ps_edit(PS_MODE,2);
    assert(!fx_display_value(inst,PS_MOMENTARY) && !fx_foot(LLFX_FOOT_UP,FX_FOOT_PRESS));
    fx_foot(LLFX_FOOT_UP,FX_FOOT_RELEASE);
    ps_edit(PS_ALGORITHM,1); ps_edit(PS_FALL,13);
    ps_edit(PS_RATE,127);
    assert(fx_get(inst,PS_RATE)==127);
    fx_clock_snapshot(inst);
    assert(!ps_visible(inst,PS_SYNC) && !llfx_sync_frames(inst->value,0));
    ps_edit(PS_PATTERN,2);
    assert(editor_action(ED_PARAM,(uint8_t[]){0,PS_FIRST_STEP,24,0},4));
    assert(!editor_action(ED_COPY_CUSTOM,(uint8_t[]){0},1) && fx_get(inst,PS_PATTERN)==4);
    assert(fx_get(inst,PS_FIRST_STEP)==0 && fx_get(inst,PS_COUNT-1)==48);
    for (unsigned i=0;i<16;++i) ps_edit(PS_FIRST_STEP+i,3*i);
    ps_edit(PS_STEPS,2);
    ps_edit(PS_PATTERN,1);
    assert(!ps_visible(inst,PS_FIRST_STEP+2) && fx_display_value(inst,PS_FIRST_STEP+1)==31);
    ps_edit(PS_MODE,0);
    for (unsigned mode=0;mode<=2;++mode) {
        ps_edit(PS_MOMENTARY,mode);
        ps_edit(PS_MOM_RETRIG,mode==0);
        assert(!fx_foot(LLFX_FOOT_UP,FX_FOOT_PRESS));
        assert(llfx_foot_held(inst->value,LLFX_FOOT_UP));
        fx_foot(LLFX_FOOT_UP,FX_FOOT_RELEASE);
    }
    ps_edit(PS_MOM_RETRIG,1);
    fx_foot(LLFX_FOOT_UP,FX_FOOT_PRESS);
    assert(llfx_foot_held(inst->value,LLFX_FOOT_UP));
    tempo_mode_toggle();
    assert(!llfx_foot_held(inst->value,LLFX_FOOT_UP) && !fx_foot(LLFX_FOOT_UP,FX_FOOT_PRESS));
    unsigned seq=inst->value[LLFX_RETRIG_SEQ];
    tempo_tap(400);
    assert(inst->value[LLFX_RETRIG_SEQ]==(uint8_t)(seq+1));
    tempo_mode_toggle();
    assert(!llp_save(0,1));
    assert(store_pause_audio()>=0 && llp_boot());
    inst=fx_live.slot[0];
    assert(fx_get(inst,PS_ALGORITHM)==1 && fx_get(inst,PS_FALL)==13);
    assert(fx_get(inst,PS_RATE)==127 && fx_get(inst,PS_PATTERN)==1 && fx_get(inst,PS_STEPS)==2);
    for (unsigned i=0;i<16;++i) assert(fx_get(inst,PS_FIRST_STEP+i)==3*i);
    uint8_t q[11+sizeof(LlpFile)]={LLP_READ,1}, reply[128];
    memcpy(q+7,&llp_generation,4);
    for (unsigned at=0;at<sizeof(LlpFile);at+=n) {
        q[11]=at; q[12]=at>>8;
        assert(!llp_exchange(q,13,reply,&n) && n && n<=sizeof reply);
        if (!at) assert(fx_u32(reply)==LLP3_MAGIC && fx_u32(reply+4)==sizeof(LlpFile));
        // Use a separate buffer for the request's offset and the accumulated file.
        memcpy(fx_transfer+at,reply,n);
    }
    q[0]=LLP_PUT; q[5]=8;
    memcpy(q+11,fx_transfer,sizeof(LlpFile));
    assert(!llp_exchange(q,sizeof q,reply,&n));
    assert(!llp_apply(8));
    panel_home();
    live_mode=1;
    unsigned scene=llp_edit.scene;
    keys_at(FOOT_UP,1000);
    assert(llfx_foot_held(fx_live.slot[0]->value,LLFX_FOOT_UP) && llp_edit.scene==scene);
    keys_at(0,1300);
    assert(!llfx_foot_held(fx_live.slot[0]->value,LLFX_FOOT_UP) && llp_edit.scene==scene);
    keys_at(FOOT_UP,1400);
    keys_at(0,1699);
    assert(llp_edit.scene==(scene+1)%4 && llp_active==8);
    assert(!llp_scene(scene));
    live_mode=0;
    keys_at(FOOT_UP,1800);
    assert(llp_active==8);
    keys_at(0,1850);
    assert(llp_active==0);
    assert(!llp_apply(8));
    inst=fx_live.slot[0];
    ps_edit(PS_PATTERN,4); ps_edit(PS_STEPS,16);
    for (unsigned i=0;i<16;++i) assert(fx_get(inst,PS_FIRST_STEP+i)==3*i);
    // Build the old 33-control snapshot from this edited sound. It omitted
    // RATE bit 7 and both appended fields, but used the same MIDI indices.
    LlpPreset legacy=llp_edit;
    llp_capture(&legacy);
    uint8_t prior[24]={0};
    const uint8_t *current=inst->value+LLFX_SEQUENCE_VALUES;
    for (unsigned bit=0;bit<186;++bit)
        prior[bit/8]|=llfx_bits(current,bit+(bit>=21),1)<<(bit%8);
    memcpy(legacy.slot[0].parameter,prior,16);
    memcpy(legacy.extra[0],prior+16,8);
    legacy.slot[0].count=PS_COUNT;
    int mode=store_pause_audio();
    assert(mode>=0 && !llp_write(16,0,&legacy) && store_resume_audio(mode));
    assert(!llp_apply(16));
    inst=fx_live.slot[0];
    assert(fx_get(inst,PS_ALGORITHM)==0 && !fx_get(inst,PS_FALL));
    assert(fx_get(inst,PS_RATE)==127 && fx_get(inst,PS_GLISS_TIME)==350);
    for (unsigned i=0;i<16;++i) assert(fx_get(inst,PS_FIRST_STEP+i)==3*i);
    // Keep all five active extension sectors occupied, then interrupt each NOR
    // command updating one group. Every other group must still mount intact.
    assert(store_pause_audio()>=0);
    LlpPreset before=llp_edit;
    llp_capture(&before);
    for (unsigned group=0;group<LLP_GROUPS;++group) assert(!llp_write(8*group,0,&before));
    LlpPreset after=before;
    after.extra[0][7]^=1;
    static uint8_t snapshot[LLP_EXT_HI-LLP_LO];
    memcpy(snapshot,nor+LLP_LO,sizeof snapshot);
    unsigned start=mutations;
    assert(!llp_write(0,0,&after));
    unsigned commands=mutations-start;
    for (unsigned i=1;i<=commands;++i) {
        memcpy(nor+LLP_LO,snapshot,sizeof snapshot);
        assert(!llp_mount());
        cut_at=mutations+i; fraction=2;
        assert(llp_write(0,0,&after)==FX_IO);
        cut_at=0;
        assert(!llp_mount());
        for (unsigned g=0;g<LLP_GROUPS;++g) {
            assert(!llp_cache(8*g));
            LlpPreset *saved=&llp_bank.preset[0];
            assert(!memcmp(saved,&before,sizeof before) || (!g && !memcmp(saved,&after,sizeof after)));
        }
    }
    puts("PASS PITSCHMASCHINE copy, hidden steps, press and tap ownership, LLP3 round trip and power cuts");
    return 0;
}
