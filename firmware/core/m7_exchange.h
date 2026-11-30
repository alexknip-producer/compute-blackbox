// SPDX-License-Identifier: GPL-3.0-only
// Wire opcodes use the LLFX transaction envelope. A file is independent of
// its library slot. Import updates the stored copy; Load publishes it on stage.
enum { LLP_INFO=32, LLP_READ, LLP_PUT, LLP_CHUNK=128 };
typedef struct { uint32_t magic, size; LlpPreset preset; uint32_t crc; } LlpFile;
_Static_assert(sizeof(LlpFile)==448,"LLP1 interchange size");

static unsigned llp_import(unsigned slot, unsigned base, const LlpFile *file)
{
    if (file->magic!=LLP_MAGIC || file->size!=sizeof *file || file->crc!=llp_crc(file,sizeof *file) ||
        slot>=LLP_SLOTS || !llp_valid(&file->preset)) return FX_FORMAT;
    if (!store_supported) return FX_IO;
    // Retry after a lost ACK without another erase or an audio interruption.
    if (llp_ready && (llp_bank.used & (1u<<slot)) &&
        !memcmp(&llp_bank.preset[slot],&file->preset,sizeof file->preset)) return FX_OK;
    int mode=llp_pause();
    if (mode==-2) return FX_IO;
    unsigned rc=llp_ready ? FX_OK : llp_mount();
    if (!rc && llp_bank.generation!=base) rc=FX_ORDER;
    if (!rc) {
        LlpBank b=llp_bank;
        if (!b.used) b.selected=slot;
        b.used|=1u<<slot;
        b.preset[slot]=file->preset;
        rc=llp_checkpoint(&b);
    }
    store_resume_audio(mode);
    return rc;
}

// Reply payload always fits the existing 144-byte MIDI reply buffer.
static unsigned llp_exchange(const uint8_t *p, unsigned n, uint8_t *out, unsigned *size)
{
    if (n<7 || !fx_u32(p+1)) return FX_FORMAT;
    unsigned slot=fx_u16(p+5);
    if (p[0]==LLP_PUT) {
        if (n!=11+sizeof(LlpFile)) return FX_FORMAT;
        LlpFile f;
        memcpy(&f,p+11,sizeof f);
        return llp_import(slot,fx_u32(p+7),&f);
    }
    if (!llp_ready) return FX_IO;
    if (p[0]==LLP_INFO && n==7) {
        memcpy(out,&llp_bank.generation,4);
        out[4]=llp_bank.used;
        out[5]=llp_active<0 ? 255 : (unsigned)llp_active;
        out[6]=llp_edit.scene;
        *size=7;
        return FX_OK;
    }
    if (p[0]!=LLP_READ || n!=13 || slot>=LLP_SLOTS || !(llp_bank.used & (1u<<slot)) ||
        fx_u32(p+7)!=llp_bank.generation) return FX_ORDER;
    unsigned offset=fx_u16(p+11);
    if (offset>=sizeof(LlpFile)) return FX_BOUNDS;
    LlpFile f={.magic=LLP_MAGIC,.size=sizeof f,.preset=llp_bank.preset[slot]};
    f.crc=llp_crc(&f,sizeof f);
    *size=sizeof f-offset < LLP_CHUNK ? sizeof f-offset : LLP_CHUNK;
    memcpy(out,(const uint8_t *)&f+offset,*size);
    return FX_OK;
}
