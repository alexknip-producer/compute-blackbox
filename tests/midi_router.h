// SPDX-License-Identifier: GPL-3.0-only
static void midi_test_packet(uint32_t packet,unsigned ms)
{
    fm1_ms=usb_ms=ms;
    uint8_t wire[]={packet,packet>>8,packet>>16,packet>>24};
    assert(ep1_take(wire,sizeof wire));
    usb_music_service();
}
static unsigned midi_test_tx(void)
{
    assert(mo_w!=mo_r);
    return midi_out_q[mo_r++%MQ];
}

static uint8_t midi_test_ble[LLFX_MIDI_MAX_BYTES];
static unsigned midi_test_ble_count;
static int midi_test_send_ble(const uint8_t *bytes,unsigned n)
{
    memcpy(midi_test_ble,bytes,n);
    ++midi_test_ble_count;
    return 1;
}

static int test_midi_router(char **files)
{
    for (unsigned i=0;i<3;++i) {
        midi_probe_size[i]=read_file(files[i],midi_probe_file[i],sizeof midi_probe_file[i]);
        assert(!fx_validate(midi_probe_file[i],midi_probe_size[i]));
    }
    assert(!fx_install(midi_probe_file[1],midi_probe_size[1],0,0)); // sink before source
    assert(!fx_install(midi_probe_file[0],midi_probe_size[0],1,0));
    usb.up=usb.config=1;
    midi_register(LLFX_MIDI_USB,usb_music_send);
    usb_music_service();
    assert(!midi_thru);
    midi_test_packet(0x643c9009,10);
    run_periods(3); usb_music_service();
    run_periods(3); usb_music_service();
    assert(midi_test_tx()==0x643c9009 && mo_r==mo_w);
    midi_test_packet(0x643c9009,13); // echo of the USB output
    run_periods(3); usb_music_service();
    run_periods(3); usb_music_service();
    assert(mo_r==mo_w);

    midi_test_packet(0x643c9109,20); // channel 2 excluded by metadata
    run_periods(3); usb_music_service();
    assert(mo_r==mo_w);
    // F0 7D 01 / 02 F7
    midi_test_packet(0x017df004,31);
    midi_test_packet(0x00f70206,32);
    run_periods(3); usb_music_service();
    run_periods(3); usb_music_service();
    assert(midi_test_tx()==0x017df004 && midi_test_tx()==0x00f70206 && mo_r==mo_w);
    midi_test_packet(0x3200f004,35);
    midi_test_packet(0x00f70106,36); // reserved editor signature
    run_periods(3); usb_music_service();
    run_periods(3); usb_music_service();
    assert(mo_r==mo_w);
    midi_test_packet(0x0102f203,37); // song position
    run_periods(3); usb_music_service();
    run_periods(3); usb_music_service();
    assert(midi_test_tx()==0x0102f203);

    llp_learn(1,0);
    midi_test_packet(0x7f35b00b,50);
    assert(!llp_learning && llp_edit.midi[0].cc==53);
    // Learn changed only the map. This CC changes the native control.
    midi_test_packet(0x7f35b00b,60);
    assert(fx_get(fx_live.slot[1],0)==1);
    midi_clock_source=MIDI_CLOCK_INTERNAL;
    midi_test_packet(0xf80f,70);
    assert(!tempo_clock.active);
    midi_clock_source=MIDI_CLOCK_USB;
    for (unsigned i=0;i<=24;++i) midi_test_packet(0xf80f,100+21*i);
    assert(tempo_clock.bpm==119);
    midi_test_packet(0xfc0f,625); midi_test_packet(0xf80f,630);
    assert(!tempo_clock.active && midi_clock_stopped);
    midi_test_packet(0xfb0f,650); midi_test_packet(0xf80f,660);
    assert(tempo_clock.active);

    // Check an offset within a block and stale output invalidation.
    FxInstance *source=fx_live.slot[1];
    source->midi_read=midi_rx_write; // the earlier Clock bursts were deliberately not processed
    LlfxMidiEvent event={.frame=clock_frame+3,.source=LLFX_MIDI_USB,.length=3,.bytes={0x90,52,75}};
    midi_ingest(&event,680,680);
    midi_job_begin(&midi_sync_job,source,clock_frame,8,source->value);
    assert(midi_sync_job.block.count && llfx_midi_offset(&midi_sync_job.block,
           &midi_sync_job.block.input[midi_sync_job.block.count-1])==3);
    midi_probe_process(NULL,source->value,NULL,8);
    midi_disconnect(LLFX_MIDI_USB);
    unsigned written=midi_tx_write;
    midi_job_end(&midi_sync_job,source);
    midi_port_set(source->value,NULL);
    assert(midi_tx_write==written && !tempo_clock.active);
    midi_job_begin(&midi_sync_job,source,clock_frame,8,source->value);
    assert(midi_sync_job.block.reset&(1u<<LLFX_MIDI_USB));
    midi_port_set(source->value,NULL);
    for (unsigned i=0;i<MIDI_RX+1;++i) {
        event.bytes[1]=i;
        midi_ingest(&event,700,700);
    }
    midi_job_begin(&midi_sync_job,source,clock_frame,8,source->value);
    assert(midi_sync_job.block.reset==MIDI_RESET_ALL && !midi_sync_job.block.count && midi_rx_overruns);
    midi_port_set(source->value,NULL);

    // A real wet mailbox job returns this note only when reaped by CPU0.
    assert(!fx_install(midi_probe_file[2],midi_probe_size[2],1,0));
    mo_r=mo_w; usb_music_service(); mo_r=mo_w;
    midi_test_packet(0x533d9009,800);
    for (unsigned i=0;i<18;++i) {run_periods(1); run_job();}
    usb_music_service();
    int wet_note=0;
    while (mo_r!=mo_w) wet_note |= midi_test_tx()==0x533d9009;
    assert(wet_note);

    // The neutral transport contract supports Thru, echo suppression and a
    // selected clock independently of the USB transport implementation.
    midi_register(LLFX_MIDI_BLE,midi_test_send_ble);
    event=(LlfxMidiEvent){.frame=clock_frame,.source=LLFX_MIDI_USB,.length=3,.bytes={0x90,65,99}};
    midi_ingest(&event,900,900);
    assert(!midi_test_ble_count);
    midi_thru=1;
    midi_ingest(&event,901,901);
    assert(midi_test_ble_count==1 && !memcmp(midi_test_ble,event.bytes,3));
    event.source=LLFX_MIDI_BLE;
    midi_ingest(&event,902,902);
    assert(mo_w==mo_r);
    midi_clock_source=MIDI_CLOCK_BLE;
    midi_reset_clock();
    midi_test_packet(0xf80f,920);
    assert(!tempo_clock.active && midi_test_ble_count==1);
    event.length=1;
    event.bytes[0]=0xf8;
    midi_ingest(&event,930,930);
    assert(tempo_clock.active && midi_test_tx()==0xf80f && mo_r==mo_w);
    midi_disconnect(LLFX_MIDI_BLE);
    midi_service_output(931);
    assert(!tempo_clock.active && midi_test_ble_count==2 &&
           midi_test_ble[0]==0xb0 && midi_test_ble[1]==120);
    // Exercise the same physical egress used by synchronous managed voices.
    // The test MIDI Thru note above belongs to the legacy transport.
    midi_thru=0;
    mo_r=mo_w;
    MidiVoiceState *voice=&midi_voices[0];
    voice->desired=(LlfxMidiVoice){.note=43,.channel=5,.velocity=92,.ports=3,.bend=8200,.strike=1};
    midi_voice_instances=midi_voice_pending=1;
    midi_service_output(932);
    assert(midi_test_tx()==0x4008e50e && midi_test_tx()==0x5c2b9509);
    unsigned ble_count=midi_test_ble_count;
    midi_register(LLFX_MIDI_BLE,NULL);
    midi_disconnect(LLFX_MIDI_BLE);
    midi_service_output(933);
    assert(mo_w==mo_r && midi_test_ble_count==ble_count);
    voice->desired.note=47;
    midi_voice_pending|=1;
    midi_service_output(934);
    assert(midi_test_tx()==0x002b8508 && midi_test_tx()==0x5c2f9509 && mo_r==mo_w);
    midi_register(LLFX_MIDI_BLE,midi_test_send_ble);
    midi_service_output(935);
    assert(midi_test_ble_count==ble_count+4 && midi_test_ble[1]==47 && mo_w==mo_r);
    // Retire the bank while disconnected. Reconnect still owes the old
    // individual Note Off and centre bend, even after removal from the graph.
    midi_register(LLFX_MIDI_BLE,NULL);
    midi_disconnect(LLFX_MIDI_BLE);
    midi_voice_clear(1);
    midi_voice_instances=0;
    midi_service_output(936);
    assert(midi_test_tx()==0x002f8508 && midi_test_tx()==0x4000e50e && mo_r==mo_w);
    ble_count=midi_test_ble_count;
    midi_register(LLFX_MIDI_BLE,midi_test_send_ble);
    midi_service_output(937);
    assert(midi_test_ble_count==ble_count+2 && midi_test_ble[0]==0xe5);
    assert(!voice->sent[0].velocity && !voice->sent[1].velocity);
    puts("PASS MIDI USB I/O, SysEx, explicit buses, echo, Learn, Clock, reset, overflow, wet and transport adapter");
    return 0;
}
