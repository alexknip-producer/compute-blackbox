// SPDX-License-Identifier: GPL-3.0-only
// Foreground reconciles each physical port independently. Only the newest
// target survives a busy link. Releases take priority over replacement notes.
static int midi_voice_send(unsigned port,unsigned status,unsigned a,unsigned b)
{
    LlfxMidiEvent event={.length=3,.bytes={status,a,b}};
    if (!midi_transport[port].send(event.bytes,3)) return 0;
    unsigned i=midi_echo_next[port]++%8;
    midi_echo[port][i].fingerprint=midi_fingerprint(&event);
    midi_echo[port][i].at=midi_now;
    return 1;
}

static int midi_voice_sync(unsigned port,LlfxMidiVoice *sent,LlfxMidiVoice target,int release)
{
    if (!(target.ports&(1u<<port))) target.velocity=0;
    if (sent->velocity && (release || !target.velocity || sent->channel!=target.channel ||
        sent->note!=target.note || sent->strike!=target.strike)) {
        if (!midi_voice_send(port,0x80|sent->channel,sent->note,0)) return 0;
        sent->velocity=0;
    }
    if (sent->bend!=8192 && (release || !target.velocity || sent->channel!=target.channel)) {
        if (!midi_voice_send(port,0xe0|sent->channel,0,64)) return 0;
        sent->bend=8192;
    }
    if (!target.velocity) return 1;
    if (sent->bend!=target.bend) {
        if (!midi_voice_send(port,0xe0|target.channel,target.bend&127,target.bend>>7)) return 0;
        sent->channel=target.channel;
        sent->bend=target.bend;
    }
    if (!sent->velocity) {
        if (!midi_voice_send(port,0x90|target.channel,target.note,target.velocity)) return 0;
        sent->velocity=target.velocity;
        sent->note=target.note;
        sent->channel=target.channel;
        sent->strike=target.strike;
    }
    return 1;
}

static void midi_voice_service(void)
{
    fm1_irq_off();
    uint32_t todo=midi_voice_pending;
    midi_voice_pending=0;
    fm1_irq_on();
    for (;todo;todo&=todo-1) {
        unsigned i=__builtin_ctz(todo);
        MidiVoiceState *v=&midi_voices[i];
        fm1_irq_off();
        LlfxMidiVoice target=v->desired;
        unsigned release=v->release;
        v->release=0;
        fm1_irq_on();
        unsigned retry=0;
        for (unsigned port=0;port<2;++port) {
            unsigned mask=1u<<port;
            if (!(midi_voice_connected&mask)) {
                // Keep cleanup for disconnected and retired instances.
                retry|=release&mask;
                continue;
            }
            LlfxMidiVoice sent=v->sent[port];
            if (!midi_voice_sync(port,&sent,target,release&mask)) retry|=mask;
            fm1_irq_off();
            v->sent[port]=sent;
            fm1_irq_on();
        }
        fm1_irq_off();
        v->release|=retry&release;
        if (retry&midi_voice_connected) midi_voice_pending|=1u<<i;
        fm1_irq_on();
    }
}
