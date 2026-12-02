// SPDX-License-Identifier: GPL-3.0-only
static int test_quadramaschine_storage(const char *file,const char *upgrade)
{
    static uint8_t bytes[65534];
    unsigned n=read_file(file,bytes,sizeof bytes);
    assert(!fx_validate(bytes,n) && bytes[32]==45 && fx_snapshot_bytes(bytes)==32);
    assert(fx_param(bytes,44)[20]+fx_param(bytes,44)[21]==256);
    assert(fx_raw_input_requested(bytes));
    memset(nor,0xff,sizeof nor);
    store_supported=require_drained=1;
    assert(!llp_boot() && !store_mount());
    assert(!store_edit(fx_u32(bytes+12),bytes,n,0));
    assert(!fx_install(bytes,n,0,0));
    FxInstance *inst=fx_live.slot[0];
    unsigned values[45];
    for (unsigned i=0;i<45;++i) {
        FxControl c=fx_control(bytes,i);
        values[i]=i%2 || i==44 ? c.max : c.min;
        fx_put(inst->image,inst->value,i,values[i]);
    }
    MicroRecord row;
    micro_capture(inst,&row);
    assert(!micro_write(0,&row) && row.reserved[1]);
    assert(!llp_save(0,1));
    if (upgrade) {
        n=read_file(upgrade,bytes,sizeof bytes);
        unsigned rc=store_edit(fx_u32(bytes+12),bytes,n,0);
        if (rc==FX_STATE_RAM) {
            // The live V1 and V2 states cannot coexist during atomic staging.
            assert(!llp_new());
            rc=store_edit(fx_u32(bytes+12),bytes,n,0);
        }
        assert(!rc);
    }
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
        fx_put(inst->image,inst->value,2,mode);
        assert(!fx_meta_visible(inst,1) && fx_meta_visible(inst,2));
        assert(fx_meta_visible(inst,3)==mode && fx_meta_visible(inst,4)==mode);
        for (unsigned i=13;i<45;i+=8) {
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
