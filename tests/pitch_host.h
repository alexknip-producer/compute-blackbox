// SPDX-License-Identifier: GPL-3.0-only
static int test_pitch_chain(char **argv)
{
    unsigned k = read_file(argv[1], fx_transfer, sizeof fx_transfer);
    amp_size = read_file(argv[2], amp_file, sizeof amp_file);
    cab_bytes = read_file(argv[3], cab_image, sizeof cab_image);
    pitch_bytes = read_file(argv[4], pitch_image, sizeof pitch_image);
    assert(!set_latency(DMA48_8, 80));
    assert(!fx_install(fx_transfer, k, 0, 0));
    assert(!fx_install(amp_file, amp_size, 1, 0));
    assert(!editor_action(ED_PARAM, (uint8_t[]){1,0,3,0}, 4));
    assert(!fx_install(cab_image, cab_bytes, 2, 0));
    assert(fx_live.slot[2]->process == cab_open_process);

    FxSetup next = fx_live;
    probe_on = 1;
    assert(!fx_stage(&next, pitch_image, pitch_bytes, 3, 0));
    FxInstance *pitch = next.slot[3];
    assert(pitch->process == timed_pitch && probe_frames == 2*12288);
    assert(pitch->ticks16 >= 600 && pitch->ticks8 >= 600);
    assert(pitch->window_ticks[2] >= pitch->ticks16 && pitch->window_ticks[2] < 8*pitch->ticks16);
    for (unsigned i = 0; i < fx_state_bytes(pitch_image); ++i) assert(!pitch->state[i]);
    assert(!fx_stage(&next, pitch_image, pitch_bytes, 4, 0) && probe_frames == 2*12288);
    next.slot[4] = 0;
    next.enabled &= ~(1u << 4);
    probe_on = 0;
    assert(!fx_publish(&next));
    llp_bind_chain();
    assert(assigned_slot(0)==0 && llp_category_button(pitch)==0);
    assert(!fx_toggle(0)); // Bypass KENTAUR, leave POLY PITCH running.
    panel_lights(100);
    assert((~leds_byte & 2) && shortcut_slot(0)==3);
    panel_home(); panel_shortcut(0);
    assert(page==FX_VIEW && fx_selected==3);
    shortcut_tap(0);
    panel_lights(200);
    assert(!(~leds_byte & 2));
    shortcut_hold(0);
    assert(fx_selected==0);
    shortcut_hold(0);
    assert(fx_selected==3);
    shortcut_tap(0);
    assert(!fx_toggle(0));
    panel_home();
    for (unsigned j = 1; j <= 5; ++j) {
        assert(!set_latency(latency_modes[j], 80));
        unsigned before = dma.stats->transfers, faults = dma.stats->faults;
        for (unsigned shift = 50; shift <= 100; shift += 5) {
            assert(!editor_action(ED_PARAM, (uint8_t[]){3,0,shift,0}, 4));
            assert(!editor_action(ED_PARAM, (uint8_t[]){3,2,100-shift,0}, 4));
            run_periods(64);
            adaptive_service();
        }
        if (!running || dma.stats->transfers <= before || dma.stats->faults != faults)
            fprintf(stderr, "DMA%u running=%u transfers=%u/%u faults=%u/%u expired=%u reclaimed=%u active=%u\n",
                    dma.mode->frames, running, before, dma.stats->transfers, faults, dma.stats->faults,
                    dma.stats->expired, dma.stats->reclaimed, dma.stats->active_reject);
        assert(running && dma.stats->transfers > before && dma.stats->faults == faults);
    }
    assert(!set_latency(-1, 80));
    mode_is(8);
    // Exhaust all isolated estimates, then inject repeated full-route pressure.
    // Each larger size must actually pass startup. At DMA128 keep the epoch.
    fx_live.slot[0]->ticks8 = fx_live.slot[0]->ticks16 = 500 * FM1_TICKS_PER_US;
    for (unsigned j = 1; j <= 5; ++j) {
        mode_is(8u << (j-1));
        dma_meter.block_window = dma_meter.previous_service = period;
        for (unsigned i = 0; i < 3; ++i) adaptive_observe(period, 1, 0);
        assert(adaptive_pending);
        adaptive_service();
    }
    mode_is(128);
    unsigned before = dma.stats->transfers, starts = opens;
    assert(running && adaptive_warning);
    assert(!editor_action(ED_PARAM, (uint8_t[]){3,0,50,0}, 4));
    run_periods(40);
    adaptive_service();
    assert(dma.stats->transfers > before && running && starts == opens && !audio_stop_reason);
    puts("PASS live SHIFT/GLIDE, warmed peaks and sliding windows, MINIMAL pressure through DMA128");
    return 0;
}
