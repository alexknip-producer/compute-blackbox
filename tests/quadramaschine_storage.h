// SPDX-License-Identifier: GPL-3.0-only
static int test_quadramaschine_storage(const char *file)
{
    static uint8_t bytes[65534];
    unsigned n=read_file(file,bytes,sizeof bytes);
    assert(!fx_validate(bytes,n) && bytes[32]==38 && fx_snapshot_bytes(bytes)==32);
    assert(fx_param(bytes,37)[20]+fx_param(bytes,37)[21]==209);
    assert(fx_raw_input_requested(bytes));
    memset(nor,0xff,sizeof nor);
    store_supported=require_drained=1;
    assert(!llp_boot() && !store_mount());
    assert(!store_edit(fx_u32(bytes+12),bytes,n,0));
    assert(!fx_install(bytes,n,0,0));
    FxInstance *inst=fx_live.slot[0];
    assert(fx_get(inst,0)==0 && fx_get(inst,1)==0 && fx_get(inst,6)==54 && fx_get(inst,7)==31);
    assert(fx_get(inst,4)==61 && fx_meta_order(inst,4)==4 && fx_meta_order(inst,5)==5);
    assert(fx_get(inst,14)==51 && fx_get(inst,15)==36);
    // A cold probe can exceed every size while the warmed current setting
    // fits DMA8. A changed parameter must invalidate that measured allowance.
    assert(!set_latency(DMA48_64,80));
    FxSetup measured_graph={.slot={inst},.enabled=1};
    assert(!fx_publish(&measured_graph));
    unsigned saved8=inst->ticks8, saved16=inst->ticks16;
    inst->ticks8=inst->ticks16=400*FM1_TICKS_PER_US;
    memset(inst->window_ticks,0,sizeof inst->window_ticks);
    inst->budget_frames=0;
    memset(timings,0,sizeof timings);
    observing=0;
    assert(plan_graph(&measured_graph,0,-1,90).mode<0);
    uint32_t key=fx_budget_key(inst);
    for (unsigned frame=0;frame<48000;frame+=8)
        fx_budget_observe(inst,8,40*FM1_TICKS_PER_US,key);
    assert(plan_graph(&measured_graph,0,-1,90).mode==DMA48_8);
    GraphKey before_key=graph_key(&measured_graph,0);
    unsigned value=fx_get(inst,0);
    fx_put(inst->image,inst->value,0,value==0 ? 1 : 0);
    GraphKey after_key=graph_key(&measured_graph,0);
    assert(memcmp(&before_key,&after_key,sizeof before_key));
    assert(plan_graph(&measured_graph,0,-1,90).mode<0);
    fx_put(inst->image,inst->value,0,value);
    fixed_mode=-1;
    clock_ticks+=2100000u*FM1_TICKS_PER_US;
    next_event=clock_ticks+period;
    adaptive_pending=0;
    adaptive_service();
    mode_is(8);
    puts("PASS measured LLFX admission, parameter invalidation and automatic DMA64 to DMA8");
    inst->ticks8=saved8; inst->ticks16=saved16;
    unsigned values[38];
    for (unsigned i=0;i<38;++i) {
        FxControl c=fx_control(bytes,i);
        values[i]=i%2 || (i>=6 && (i-6)%8==0) ? c.max : c.min;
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
    for (unsigned i=0;i<38;++i) assert(fx_get(inst,i)==values[i]);
    for (unsigned i=0;i<38;++i) fx_put(inst->image,inst->value,i,fx_control(bytes,i).initial);
    assert(!micro_row(inst,MICRO_USER,&row) && !micro_apply(inst,&row));
    for (unsigned i=0;i<38;++i) assert(fx_get(inst,i)==values[i]);
    fx_put(inst->image,inst->value,0,1);
    fx_put(inst->image,inst->value,1,0);
    for (int mode=0;mode<2;++mode) {
        fx_put(inst->image,inst->value,1,mode);
        assert(fx_meta_visible(inst,0) && fx_meta_visible(inst,1));
        assert(fx_meta_visible(inst,2)==mode && fx_meta_visible(inst,3)==mode);
        for (unsigned i=6;i<38;i+=8) {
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
    puts("PASS QUADRAMASCHINE 38-field LLP and Micro Preset recall, Tap Tempo and MIDI Clock");
    return 0;
}
