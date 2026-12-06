// SPDX-License-Identifier: GPL-3.0-only
// Foreground only. Each transport retains just the latest unsent revision.
enum { ED_EVENTS=59, ED_EVENT_FRAME=0x4a, ED_EVENT_BYTES=11, ED_LEASE_MS=6000 };
typedef struct {
    uint32_t token, renewed, generation, revision, due;
    uint32_t sent, coalesced, throttled;
    uint16_t sequence;
    uint8_t repeat_ms, announced, waiting;
} EditorEvents;

static EditorEvents usb_events;
#if COMPUTE_BLE
static EditorEvents ble_events;
#endif

static __attribute__((noinline)) unsigned editor_events_request(EditorEvents *s,const uint8_t *p,unsigned n,
                                      uint8_t *reply,uint32_t now,uint32_t generation)
{
    unsigned index=fx_u16(p+5);
    if (!fx_u32(p+1)) return 0;
    if (index==1 && n==7) {
        reply[7]=FX_OK;
        ota_wr32(reply+8,s->sent);
        ota_wr32(reply+12,s->coalesced);
        ota_wr32(reply+16,s->throttled);
        return 20;
    }
    if (index || n!=12 || p[7]!=1) return 0;
    uint32_t token=fx_u32(p+8);
    if (token && (token!=s->token || generation!=s->generation ||
                  now-s->renewed>=ED_LEASE_MS)) {
        s->announced=s->waiting=0;
        s->sequence=0;
        s->repeat_ms=0;
        s->due=now;
    }
    s->token=token;
    s->generation=generation;
    s->renewed=now;
    reply[7]=FX_OK;
    return 8;
}

static int editor_events_active(EditorEvents *s,uint32_t now)
{
    if (now-s->renewed>=ED_LEASE_MS) s->token=0;
    return s->token!=0;
}

static __attribute__((noinline)) void editor_events_emit(EditorEvents *s,uint32_t now,uint32_t revision,
                               unsigned floor_ms,int wireless)
{
    if (s->waiting && s->revision!=revision) ++s->coalesced;
    if (!s->announced || s->revision!=revision) s->waiting=1;
    s->revision=revision;
    if (!s->waiting || (int32_t)(now-s->due)<0) return;
    uint16_t next=s->sequence+1;
    uint8_t packet[ED_EVENT_BYTES]={1};
    ota_wr32(packet+1,s->token);
    packet[5]=next;
    packet[6]=next>>8;
    ota_wr32(packet+7,revision);
    int ok=0;
    if (!wireless) {
        enum { wire_bytes=2+((7+ED_EVENT_BYTES)*8+6)/7, packets=(wire_bytes+2)/3 };
        // The foreground is the sole producer. The USB IRQ only frees room.
        if (usb.config && so_w-so_r<=SXQ-packets)
            ok=ota_send_msg(ED_EVENT_FRAME,packet,sizeof packet)==0;
    }
#if COMPUTE_BLE
    else ok=bt_editor_event(s->generation,packet,sizeof packet);
#endif
    if (ok) {
        s->sequence=next;
        s->announced=1;
        s->waiting=0;
        ++s->sent;
        if (s->repeat_ms>floor_ms) s->repeat_ms-=8;
    } else {
        ++s->throttled;
        if (s->repeat_ms<160) s->repeat_ms+=16;
    }
    s->due=now+((s->repeat_ms>floor_ms) ? s->repeat_ms : floor_ms);
}

static void editor_events_service(int transfer_busy,int wireless_ready,uint32_t now)
{
    static uint32_t sampled;
    if (!usb.config) usb_events.token=0;
    int usb_on=editor_events_active(&usb_events,now), ble_on=0;
#if COMPUTE_BLE
    if (!wireless_ready) ble_events.token=0;
    ble_on=editor_events_active(&ble_events,now);
#else
    (void)wireless_ready;
#endif
    if ((!usb_on && !ble_on) || transfer_busy || now-sampled<32) return;
    sampled=now;
    uint32_t revision=editor_revision();
    if (usb_on) editor_events_emit(&usb_events,now,revision,32,0);
#if COMPUTE_BLE
    if (ble_on) editor_events_emit(&ble_events,now,revision,64,1);
#endif
}
