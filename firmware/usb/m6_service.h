// SPDX-License-Identifier: GPL-3.0-only
static int store_service(const uint8_t *p, unsigned decoded)
{
    uint8_t reply[8 + 33 * STORE_SLOTS];
    memcpy(reply, p, 7);
    unsigned n = 8;
    if (p[0] == FX_LIST && decoded == 14 && fx_u32(p+1) && !fx_u16(p+5)) {
        reply[7] = store_ready ? FX_OK : FX_IO;
        if (store_ready) {
            for (unsigned i = 0; i < STORE_SLOTS; ++i) {
                const StoreEntry *e = &catalog[i];
                if (!e->head.id) continue;
                ota_wr32(reply+n, e->head.id);
                ota_wr32(reply+n+4, e->head.version);
                ota_wr32(reply+n+8, e->head.generation);
                reply[n+12] = e->damaged;
                memcpy(reply+n+13, e->name, 20);
                n += 33;
            }
        }
    } else if (p[0] == FX_REMOVE && decoded == 22 && fx_u32(p+1) && !fx_u16(p+5)) {
        uint32_t id = fx_u32(p+7), generation = fx_u32(p+11);
        reply[7] = store_edit(id, 0, 0, generation);
    } else return 0;
    ota_send_msg(FX_REPLY, reply, n);
    return 1;
}
