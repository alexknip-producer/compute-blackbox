// SPDX-License-Identifier: GPL-3.0-only
// Called by the foreground after M-UPGRADE framing and checksum verification.
enum { FX_COMMAND = 0x48, FX_REPLY = 0x49, FX_BEGIN = 1, FX_WRITE, FX_COMMIT, FX_PERSIST, FX_LIST, FX_REMOVE };
static struct {
    uint8_t data[FX_CAPACITY];
    uint32_t id;
    unsigned size, received, slot, parallel, committed;
} fx_upload;

static unsigned fx_request(const uint8_t *p, unsigned n)
{
    if (n < 7) return FX_FORMAT;
    uint32_t id = fx_u32(p+1);
    unsigned offset = fx_u16(p+5);
    if (!id) return FX_ORDER;
    if (p[0] == FX_BEGIN) {
        if (n != 9 || offset < FX_HEADER+4 || offset > FX_CAPACITY ||
            p[7] >= FX_SLOTS || p[8] > 1) return FX_BOUNDS;
        if (id == fx_upload.id) {
            return offset == fx_upload.size && p[7] == fx_upload.slot &&
                   p[8] == fx_upload.parallel ? FX_OK : FX_ORDER;
        }
        fx_upload.id = id;
        fx_upload.size = offset;
        fx_upload.slot = p[7];
        fx_upload.parallel = p[8];
        fx_upload.received = fx_upload.committed = 0;
        return FX_OK;
    }
    if (id != fx_upload.id) return FX_ORDER;
    if (p[0] == FX_WRITE) {
        unsigned len = n-7;
        if (!len || len > 256 || offset > fx_upload.size || len > fx_upload.size-offset)
            return FX_BOUNDS;
        if (offset < fx_upload.received && len <= fx_upload.received-offset)
            return memcmp(fx_upload.data+offset, p+7, len) ? FX_ORDER : FX_OK;
        if (offset != fx_upload.received) return FX_ORDER;
        memcpy(fx_upload.data+offset, p+7, len);
        fx_upload.received += len;
        return FX_OK;
    }
#if COMPUTE_M6
    if (p[0] == FX_PERSIST) {
        if (n != 7 || offset != fx_upload.size || offset != fx_upload.received) return FX_ORDER;
        if (fx_upload.committed) return fx_upload.committed == FX_PERSIST ? FX_OK : FX_ORDER;
        unsigned rc = store_edit(fx_u32(fx_upload.data+12), fx_upload.data, offset, 0);
        if (!rc) fx_upload.committed = FX_PERSIST;
        return rc;
    }
    if (fx_upload.committed == FX_PERSIST) return FX_ORDER;
#endif
    if (p[0] != FX_COMMIT || n != 7 || offset != fx_upload.size ||
        offset != fx_upload.received) return FX_ORDER;
    if (fx_upload.committed) return FX_OK;
    unsigned status = fx_install(fx_upload.data, offset, fx_upload.slot, fx_upload.parallel);
    if (!status) {
        fx_upload.committed = 1;
        panel_effect_open(fx_upload.slot);
    }
    return status;
}
