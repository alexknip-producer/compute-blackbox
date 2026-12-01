// SPDX-License-Identifier: GPL-3.0-only
// Wire opcodes use the LLFX transaction envelope. A file is independent of
// its library slot. Import updates the stored copy; Load publishes it on stage.
enum { LLP_INFO=32, LLP_READ, LLP_PUT, LLP_CHUNK=128 };
typedef struct { uint32_t magic, size; LlpPreset preset; uint32_t crc; } LlpFile;
_Static_assert(sizeof(LlpFile)==584,"LLP2 interchange size");

static unsigned llp_import(unsigned slot, unsigned base, const LlpFile *file)
{
    if (file->magic!=LLP3_MAGIC || file->size!=sizeof *file || file->crc!=llp_crc(file,sizeof *file) ||
        slot>=LLP_SLOTS || !llp_valid(&file->preset)) return FX_FORMAT;
    if (!store_supported) return FX_IO;
    // Retry after a lost ACK without another erase or an audio interruption.
    if (llp_ready && llp_cached == (int)(slot/LLP_PER_GROUP) && llp_exists(slot) &&
        !memcmp(&llp_bank.preset[slot%LLP_PER_GROUP],&file->preset,sizeof file->preset)) return FX_OK;
    int mode=llp_pause();
    if (mode==-2) return FX_IO;
    unsigned rc = llp_cache(slot);
    if (!rc && llp_exists(slot) && !memcmp(&llp_bank.preset[slot%LLP_PER_GROUP], &file->preset, sizeof file->preset)) {
        return store_resume_audio(mode) ? FX_OK : FX_MODE;
    }
    if (!rc && llp_generation!=base) rc=FX_ORDER;
    if (!rc) {
        LlpBank b=llp_bank;
        b.selected = llp_selected==LLP_SLOTS ? slot : llp_selected;
        b.used |= 1u<<(slot%LLP_PER_GROUP);
        b.preset[slot%LLP_PER_GROUP]=file->preset;
        rc=llp_checkpoint(&b);
        if (!rc) ++preset_epoch;
        if (!rc && (int)slot==llp_active) {
            saved_sound=file->preset;
            llp_quiet_frames=-1;
            panel_dirty=1;
        }
    }
    return store_resume_audio(mode) ? rc : FX_MODE;
}

// Reply payload always fits the existing 144-byte MIDI reply buffer.
static unsigned llp_exchange(const uint8_t *p, unsigned n, uint8_t *out, unsigned *size)
{
    if (n<7 || !fx_u32(p+1)) return FX_FORMAT;
    unsigned slot=fx_u16(p+5);
    if (p[0]==LLP_PUT) {
        LlpFile f={.magic=0};
        if (n==11+sizeof f) memcpy(&f,p+11,sizeof f);
        else if (n==11+456 && fx_u32(p+11)==LLP_MAGIC && fx_u32(p+15)==456 &&
                 fx_u32(p+n-4)==llp_crc(p+11,456)) {
            f.magic=LLP3_MAGIC; f.size=sizeof f;
            memcpy(&f.preset,p+19,LLP2_PRESET_BYTES);
            if (llp_extended(&f.preset)) return FX_FORMAT;
            f.crc=llp_crc(&f,sizeof f);
        } else if (n==11+448 && fx_u32(p+11)==LLP1_MAGIC && fx_u32(p+15)==448 &&
                 fx_u32(p+n-4)==llp_crc(p+11,448)) {
            f.magic=LLP3_MAGIC; f.size=sizeof f;
            memcpy(&f.preset,p+19,LLP1_PRESET_BYTES);
            if (llp_extended(&f.preset)) return FX_FORMAT;
            memcpy(f.preset.scene_color,default_scene_colors,sizeof f.preset.scene_color);
            f.crc=llp_crc(&f,sizeof f);
        } else return FX_FORMAT;
        return llp_import(slot,fx_u32(p+7),&f);
    }
    if (!llp_ready) return FX_IO;
    if (p[0]==LLP_INFO && n==7) {
        memcpy(out,&llp_generation,4);
        out[4]=LLP_SLOTS;
        for (unsigned g=0;g<LLP_GROUPS;++g) out[5+g]=llp_groups[g].used;
        out[5+LLP_GROUPS]=llp_active<0 ? 255 : (unsigned)llp_active;
        out[6+LLP_GROUPS]=llp_edit.scene;
        *size=7+LLP_GROUPS;
        return FX_OK;
    }
    if ((p[0]!=LLP_READ && p[0]!=STORAGE_PRESET) || n!=13 || slot>=LLP_SLOTS || !llp_exists(slot) ||
        fx_u32(p+7)!=llp_generation) return FX_ORDER;
    unsigned offset=fx_u16(p+11);
    if (offset>=sizeof(LlpFile)) return FX_BOUNDS;
    if (llp_cached != (int)(slot/LLP_PER_GROUP)) {
        int mode=llp_pause();
        if (mode==-2) return FX_IO;
        unsigned rc=llp_cache(slot);
        if (!store_resume_audio(mode)) return FX_MODE;
        if (rc) return rc;
    }
    LlpFile f={.preset=llp_bank.preset[slot%LLP_PER_GROUP]};
    if (p[0]==STORAGE_PRESET) f.preset.scene=(int)slot==llp_active ? llp_edit.scene : llp_last_scene(slot);
    unsigned wide=p[0]==STORAGE_PRESET || llp_extended(&f.preset);
    f.magic=wide ? LLP3_MAGIC : LLP_MAGIC;
    f.size=wide ? sizeof f : 456;
    if (offset>=f.size) return FX_BOUNDS;
    uint32_t crc=llp_crc(&f,f.size);
    memcpy((uint8_t *)&f+f.size-4,&crc,4);
    *size=f.size-offset < LLP_CHUNK ? f.size-offset : LLP_CHUNK;
    memcpy(out,(const uint8_t *)&f+offset,*size);
    return FX_OK;
}
