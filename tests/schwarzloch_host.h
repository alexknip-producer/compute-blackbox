// SPDX-License-Identifier: GPL-3.0-only
static int test_schwarzloch_host(char **paths)
{
    schwarzloch_size = read_file(paths[1], schwarzloch_file, sizeof schwarzloch_file);
    memset(nor, 0xff, sizeof nor);
    store_supported = require_drained = 1;
    assert(!llp_boot() && !store_mount());
    assert(!store_change(fx_u32(schwarzloch_file+12), schwarzloch_file, schwarzloch_size, 0));
    assert(!fx_install(schwarzloch_file, schwarzloch_size, 3, 0));
    FxInstance *rev = wet.owner;
    assert(rev && rev == fx_live.slot[3] && rev->process == schwarzloch_process);
    assert(!strcmp(fx_choice(rev->image,0,2), "BLACKHOLE"));
    panel_effect_open(3);
    uint8_t settings[10];
    for (unsigned i=0; i<9; ++i) {
        unsigned before = fx_get(rev,i);
        assert(page == FX_VIEW && fx_field == i);
        panel_push();
        panel_turn(1);
        settings[i] = before+1;
        assert(fx_get(rev,i) == settings[i]);
        panel_push();
        panel_turn(1);
    }
    assert(page==FX_VIEW && fx_field==9 && fx_get(rev,9)==1);
    panel_push(); panel_turn(-1);
    assert(fx_get(rev,9)==0 && !strcmp(fx_choice(rev->image,9,0),"Off"));
    panel_turn(1); panel_push();
    settings[9]=1;
    // Restore unity dry after exercising every panel control.
    fx_put(rev->image,rev->value,8,LLFX_LEVEL_UNITY);
    settings[8]=LLFX_LEVEL_UNITY;
    assert(!llp_save(0,1) && !llp_save(1,1));
    assert(!llp_scene(1) && !fx_toggle(3));
    assert(!llp_scene(0) && wet.active);
    // Fill the tank, then recall a scene and a saved preset with no new input.
    assert(!set_latency(DMA48_8,80));
    Master unity = {.gain=GAIN_ONE, .position=50};
    no_events=1;
    int32_t in[16], out[16];
    for (unsigned t=0; t<320; ++t) {
        for (unsigned i=0; i<16; ++i) in[i] = ((int)((i+5*t)%37)-18)*30000;
        m3_transfer(&unity,in,out,16);
        if (!t) assert(!memcmp(in,out,sizeof in));
        run_job();
    }
    memset(in,0,sizeof in);
    assert(!llp_scene(1) && wet.owner == rev && !wet.active);
    for (unsigned pass=0; pass<3; ++pass) {
        unsigned audible=0;
        for (unsigned t=0; t<1200; ++t) {
            m3_transfer(&unity,in,out,16);
            for (unsigned i=0; i<16; ++i) audible |= abs(out[i]) > 8;
            run_job();
        }
        assert(audible);
        if (pass<2) {
            no_events=0;
            next_event=clock_ticks+period;
            // Preset Flash access parks the audio clock. Complete asynchronous
            // jobs between the fade IRQs and supply silence throughout recall.
            irq_input_level=0;
            run_worker_between_irqs=1;
            unsigned missed=wet.misses;
            if (!pass) {
                assert(!llp_load(2,1) && !fx_live.slot[3] && !wet.active);
            } else {
                assert(!llp_load(0,0) && fx_live.slot[3]==rev && wet.active);
                for (unsigned i=0; i<10; ++i) assert(fx_get(rev,i) == settings[i]);
            }
            assert(wet.owner==rev);
            assert(wet.misses==missed);
            run_worker_between_irqs=0;
            no_events=1;
        }
    }
    no_events=0;
    next_event=clock_ticks+period;
    // Time the full CPU0 slice independently from the subsequent worker.
    // Wall time on the host includes scheduling noise; it is not AC791N timing.
    for (unsigned frames=8; frames<=16; frames*=2) {
        assert(!set_latency(frames==8 ? DMA48_8 : DMA48_16,80));
        no_events=1;
        for (unsigned mode=0; mode<3; ++mode) {
            fx_put(rev->image,rev->value,0,mode);
            int32_t source[32], mix[32];
            uint64_t peak=0;
            for (unsigned t=0; t<4096; ++t) {
                for (unsigned i=0; i<2*frames; ++i)
                    source[i]=((int)((i+5*t)%37)-18)*30000;
                uint64_t start=elapsed_ns();
                m3_transfer(&unity,source,mix,2*frames);
                uint64_t elapsed=elapsed_ns()-start;
                if (elapsed>peak) peak=elapsed;
                run_job();
            }
            printf("host CPU0 slice wall peak, DMA%u mode %u: %llu ns\n",
                   frames,mode,(unsigned long long)peak);
        }
        no_events=0;
        next_event=clock_ticks+period;
    }
    unsigned n = read_file(paths[2],fx_transfer,sizeof fx_transfer);
    assert(!fx_install(fx_transfer,n,0,0));
    amp_size = read_file(paths[3],amp_file,sizeof amp_file);
    assert(!fx_install(amp_file,amp_size,1,0) && fx_live.slot[1]->process == ritmik_process);
    fx_put(amp_file,fx_live.slot[1]->value,0,3);
    static uint8_t ir[LIR_MAX], cab[16000];
    n = read_file(paths[5],ir,sizeof ir);
    assert(!persist_ir(ir,n,11));
    n = read_file(paths[4],cab,sizeof cab);
    assert(!fx_install(cab,n,2,0));
    fx_put(cab,fx_live.slot[2]->value,3,1);
    split_service();
    assert(spl.long_on && fx_live.enabled == 15);
    // Let CPU1 complete DSP during the real ALNK startup callbacks too.
    run_worker_between_irqs=1;
    for (unsigned dma_frames=8; dma_frames<=16; dma_frames*=2) {
        usb_dma_trial(dma_frames,44100,LOAD_IN|LOAD_OUT,1);
        usb_dma_trial(dma_frames,48000,LOAD_IN|LOAD_OUT,1);
        assert(spl.long_on && !spl.late_phases);
    }
    run_worker_between_irqs=0;
    // Force a worker deadline miss. CPU0 must keep passing immediate dry.
    FxSetup only = fx_live;
    only.enabled = 1u<<3;
    assert(!fx_publish(&only));
    no_events=1;
    unsigned waits=foreground_waits, missed=wet.misses;
    for (unsigned i=0;i<16;++i) in[i] = 30000*((int)i-7);
    for (unsigned i=0;i<32;++i) m3_transfer(&unity,in,out,16);
    assert(wet.misses>missed && waits==foreground_waits && !memcmp(in,out,sizeof in));
    run_job();
    puts("PASS SCHWARZLOCH: panel, Flash recall, scene and preset tails, dry during a CPU1 miss");
    puts("PASS KENTAUR + RITMIK LEAD + long CAB IR + SCHWARZLOCH at DMA8/16 with duplex USB");
    return 0;
}
