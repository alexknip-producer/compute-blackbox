// SPDX-License-Identifier: GPL-3.0-only
static int test_quadramaschine_storage(const char *file)
{
    static uint8_t bytes[65534];
    unsigned n=read_file(file,bytes,sizeof bytes);
    assert(!fx_validate(bytes,n) && bytes[32]==45 && fx_snapshot_bytes(bytes)==32);
    assert(fx_param(bytes,44)[20]+fx_param(bytes,44)[21]==250);
    assert(fx_raw_input_requested(bytes));
    memset(nor,0xff,sizeof nor);
    store_supported=require_drained=1;
    assert(!llp_boot() && !store_mount());
    assert(!store_edit(fx_u32(bytes+12),bytes,n,0));
    assert(!fx_install(bytes,n,0,0));
    FxInstance *inst=fx_live.slot[0];
    assert(fx_get(inst,0)==0 && fx_get(inst,1)==0 && fx_get(inst,12)==54 && fx_get(inst,13)==31);
    assert(fx_get(inst,44)==61 && fx_meta_order(inst,4)==11 && fx_meta_order(inst,5)==44);
    // Reinterpret no legacy volume as a new gain. Other V4 fields keep their values.
    uint8_t prior[32]={0};
    fx_stable_bits(prior,52,6,62);
    fx_stable_bits(prior,97,6,53);
    fx_stable_bits(prior,58,6,36);
    fx_stable_bits(prior,76,8,225);
    for (unsigned i=12;i<44;i+=8)
        assert(fx_snapshot_value(inst,prior,i,1,NULL,3)==fx_control(bytes,i).initial);
    assert(fx_snapshot_value(inst,prior,44,1,NULL,3)==53);
    assert(fx_snapshot_value(inst,prior,13,1,NULL,2)==36);
    assert(fx_snapshot_value(inst,prior,16,1,NULL,2)==225);
    assert(fx_snapshot_value(inst,prior,19,1,NULL,2)==7);
    assert(fx_snapshot_value(inst,prior,44,1,NULL,2)==61);
    unsigned values[45];
    for (unsigned i=0;i<45;++i) {
        FxControl c=fx_control(bytes,i);
        values[i]=i%2 || i==44 || i==12 || i==20 || i==28 || i==36 ? c.max : c.min;
        fx_put(inst->image,inst->value,i,values[i]);
    }
    MicroRecord row;
    micro_capture(inst,&row);
    assert(!micro_write(0,&row) && row.reserved[1]);
    assert(!llp_save(0,1));
    int mode=store_pause_audio();
    assert(mode!=-2 && !llp_mount() && !llp_cache(0));
    assert(store_resume_audio(mode) && !llp_apply(0));
    inst=fx_live.slot[0];
    for (unsigned i=0;i<45;++i) assert(fx_get(inst,i)==values[i]);
    for (unsigned i=0;i<45;++i) fx_put(inst->image,inst->value,i,fx_control(bytes,i).initial);
    assert(!micro_row(inst,MICRO_USER,&row) && !micro_apply(inst,&row));
    for (unsigned i=0;i<45;++i) assert(fx_get(inst,i)==values[i]);
    fx_put(inst->image,inst->value,0,1);
    fx_put(inst->image,inst->value,1,0);
    for (int mode=0;mode<2;++mode) {
        fx_put(inst->image,inst->value,1,mode);
        assert(fx_meta_visible(inst,0) && fx_meta_visible(inst,1));
        assert(fx_meta_visible(inst,2)==mode && fx_meta_visible(inst,3)==mode);
        for (unsigned i=12;i<44;i+=8) {
            assert(fx_meta_visible(inst,i+1)!=mode && fx_meta_visible(inst,i+2)==mode);
            assert(!memcmp(fx_param(bytes,i+1),fx_param(bytes,i+2),12));
        }
    }
    tempo_tap(1000);
    tempo_tap(1750);
    assert(llfx_master_bpm(inst->value)==80);
    assert(!llp_set_midi_bpm(1));
    for (unsigned clock=0;clock<=24;++clock)
        tempo_clock_tick(2000+clock*20,2000+clock*20);
    assert(llfx_master_bpm(inst->value)==125);
    puts("PASS QUADRAMASCHINE 45-field LLP and Micro Preset recall, Tap Tempo and MIDI Clock");
    return 0;
}
