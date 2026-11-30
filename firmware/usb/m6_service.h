// SPDX-License-Identifier: GPL-3.0-only
static int store_service(const uint8_t *p, unsigned decoded)
{
    static uint8_t last_activation[17];
    uint8_t reply[8 + 33 * 4];
    if (p[0] != FX_ACTIVATE && p[0] != FX_LIST) last_activation[0] = 0;
    memcpy(reply, p, 7);
    unsigned n = 8;
#if COMPUTE_M7
    if (p[0]>=ED_STATE && p[0]<=ED_EDIT) {
        unsigned size=0;
        reply[7]=editor_exchange(p,decoded-7,reply+8,&size);
        ota_send_msg(FX_REPLY,reply,8+size);
        return 1;
    }
    if (p[0]>=LLP_INFO && p[0]<=LLP_PUT) {
        unsigned size=0;
        reply[7]=llp_exchange(p,decoded-7,reply+8,&size);
        ota_send_msg(FX_REPLY,reply,8+size);
        return 1;
    }
#endif
#if COMPUTE_ADAPTIVE
    if (p[0] == FX_SLOT_COUNT && decoded == 14 && fx_u32(p+1) && !fx_u16(p+5)) {
        reply[7] = FX_OK;
        reply[n++] = FX_SLOTS;
#if COMPUTE_WET
        reply[n++] = 1; // asynchronous wet LLFX ABI
#if COMPUTE_M7
        reply[n++] = 1; // live editor protocol
#endif
#endif
    } else if (p[0] == FX_CLEAR_SLOT && decoded == 14 && fx_u32(p+1)) {
        unsigned slot = fx_u16(p+5);
        reply[7] = FX_BOUNDS;
        if (slot < FX_SLOTS) {
#if COMPUTE_M7
            reply[7]=chain_remove(slot);
#else
            FxSetup next = fx_live;
            next.slot[slot] = 0;
            next.enabled &= ~(1u << slot);
            reply[7] = fx_live.slot[slot] ? fx_publish(&next) : FX_OK;
            if (!reply[7]) {
                panel_select_remaining();
            }
#endif
        }
    } else
#endif
    if (p[0] == FX_LIST && decoded == 14 && fx_u32(p+1)) {
        reply[7] = store_ready ? FX_OK : FX_IO;
        if (store_ready) {
            unsigned skip = fx_u16(p+5);
            for (unsigned i = 0; i < STORE_SLOTS && n < sizeof reply; ++i) {
                const StoreEntry *e = &library.entries[i];
                if (!e->id) continue;
                if (skip) { --skip; continue; }
                ota_wr32(reply+n, e->id);
                ota_wr32(reply+n+4, e->version);
                ota_wr32(reply+n+8, e->generation);
                reply[n+12] = store_damaged[i];
                memcpy(reply+n+13, e->name, 20);
                n += 33;
            }
        }
    } else if (p[0] == FX_REMOVE && decoded == 22 && fx_u32(p+1) && !fx_u16(p+5)) {
        uint32_t id = fx_u32(p+7), generation = fx_u32(p+11);
        reply[7] = store_edit(id, 0, 0, generation);
    } else if (p[0] == FX_ACTIVATE && decoded == 24 && fx_u32(p+1) && !fx_u16(p+5)) {
        if (p[15] >= FX_SLOTS || p[16] > 1) reply[7] = FX_BOUNDS;
        else if (!memcmp(last_activation, p, sizeof last_activation)) reply[7] = FX_OK;
        else {
            fx_upload.id = 0; // The foreground transfer buffer is reused for the flash read.
            reply[7] = store_activate(fx_u32(p+7), fx_u32(p+11), p[15], p[16]);
            if (!reply[7]) memcpy(last_activation, p, sizeof last_activation);
        }
    } else return 0;
    ota_send_msg(FX_REPLY, reply, n);
    return 1;
}
