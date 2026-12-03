// SPDX-License-Identifier: GPL-3.0-only
static int usb_music_send(const uint8_t *bytes,unsigned n)
{
    if (!usb.up || !usb.config || usb.suspended) return 0;
    int sysex=bytes[0]==0xf0;
    unsigned count=sysex ? (n+2)/3 : 1;
    int sent=0;
    fm1_irq_off();
    if (midi_out_room()>=count) {
        if (sysex) {
            for (unsigned i=0;i<n;i+=3) {
                unsigned left=n-i, chunk=left>3 ? 3 : left;
                uint32_t pkt=left>3 ? 4 : 4+chunk;
                for (unsigned j=0;j<chunk;++j) pkt|=(uint32_t)bytes[i+j]<<(8*(1+j));
                midi_out_try(pkt);
            }
        } else {
            unsigned st=bytes[0];
            unsigned cin=st<0xf0 ? st>>4 : st>=0xf8 ? 15 : n==1 ? 5 : n;
            uint32_t pkt=cin|st<<8;
            for (unsigned j=1;j<n;++j) pkt|=(uint32_t)bytes[j]<<(8*(1+j));
            midi_out_try(pkt);
        }
        sent=1;
    }
    fm1_irq_on();
    return sent;
}

static void usb_music_service(void)
{
    static unsigned link;
    static uint8_t connected, sx_size;
    static uint8_t sx_bytes[LLFX_MIDI_MAX_BYTES] MIDI_STORAGE;
    unsigned now_connected=usb.up && usb.config && !usb.suspended;
    if (midi_usb_lost || (connected && (!now_connected || link!=midi_out_link())) || midi_in_overflow) {
        fm1_irq_off();
        mi_r=mi_w; // discard an incomplete stream
        midi_in_overflow=midi_usb_lost=0;
        fm1_irq_on();
        sx_size=0;
        midi_disconnect(LLFX_MIDI_USB);
    }
    if (connected!=now_connected || (!now_connected && midi_transport[LLFX_MIDI_USB].send))
        midi_register(LLFX_MIDI_USB,now_connected ? usb_music_send : 0);
    connected=now_connected;
    link=midi_out_link();
    uint32_t end=mi_w;
    while (mi_r!=end) {
        unsigned at=mi_r%MQ, pkt=midi_in_q[at], cin=pkt&15, status=(pkt>>8)&255;
        uint32_t received=midi_in_ms[at];
        LlfxMidiEvent event={.frame=midi_in_frame[at],.source=LLFX_MIDI_USB};
        RING_PUBLISH();
        ++mi_r;
        if (cin>=4 && cin<=7 && status!=0xf6) {
            unsigned count=cin==4 ? 3 : cin-4;
            if (status==0xf0) sx_size=0;
            if (sx_size+count>sizeof sx_bytes) {sx_size=0; continue;}
            for (unsigned i=0;i<count;++i) sx_bytes[sx_size++]=(uint8_t)(pkt>>(8+8*i));
            if (cin==4) continue;
            event.length=sx_size;
            memcpy(event.bytes,sx_bytes,sx_size);
            sx_size=0;
        } else {
            event.length=midi_message_size(status);
            for (unsigned i=0;i<event.length;++i) event.bytes[i]=(uint8_t)(pkt>>(8+8*i));
        }
        midi_ingest(&event,received,usb_ms);
    }
    tempo_clock_idle(usb_ms);
    midi_service_output(usb_ms);
}
