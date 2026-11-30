// SPDX-License-Identifier: GPL-3.0-only
#include "m6_layout.h"
enum { STORE_SECTORS = (M6_STORE_HI-M6_STORE_LO)/M6_SECTOR, STORE_SLOTS = STORE_SECTORS-2,
       STORE_PAYLOAD = M6_SECTOR-256, STORE_MAGIC = 0x3242494c, LEGACY_MAGIC = 0x3646584c,
       FX_FULL = 7, FX_IO, FX_DAMAGED };
typedef struct {
    uint32_t id, version, generation, file_crc;
    uint16_t size;
    uint8_t legacy, reserved, name[20];
} StoreEntry;
typedef struct {
    uint32_t magic, revision, inverse;
    StoreEntry entries[STORE_SLOTS];
    uint8_t owner[STORE_SECTORS]; // Zero or one-based entry index, in file order.
    uint32_t checksum;
} StoreDirectory;
_Static_assert(sizeof(StoreEntry) == 40 && sizeof(StoreDirectory) <= STORE_PAYLOAD, "directory format");
static StoreDirectory library;
static uint8_t store_damaged[STORE_SLOTS];
static int directory_bank, store_ready;
static int store_read(uint32_t addr, void *p, unsigned n);
static int store_program(uint32_t addr, const void *p, unsigned n);
static int store_erase(uint32_t addr);
static uint32_t ota_crc16(const uint8_t *p, uint32_t n, uint32_t c);

static unsigned store_addr(unsigned sector) { return M6_STORE_LO + sector*M6_SECTOR; }
static unsigned store_checksum(const StoreDirectory *d)
{
    return ota_crc16((const uint8_t *)d+4, sizeof *d-8, 0);
}

// The released 971 format uses alternating pairs of sectors per module.
// Import in place. Its header occupies the first page of the selected pair.
static int store_import(void)
{
    typedef struct { uint32_t magic, gen, inverse, id, version, size, crc, seal; } OldHead;
    for (unsigned i = 0; i < 4; ++i) {
        OldHead best = {0};
        unsigned sector = 0;
        for (unsigned b = 0; b < 2; ++b) {
            OldHead h;
            unsigned s = (0x80000-M6_STORE_LO)/M6_SECTOR + i*4 + b*2;
            if (store_read(store_addr(s), &h, sizeof h)) return FX_IO;
            if (h.magic != LEGACY_MAGIC || h.gen != ~h.inverse ||
                h.seal != ota_crc16((const uint8_t *)&h+4, 24, 0) ||
                (h.id ? (!h.version || h.size < 68 || h.size > 4096) : (h.size || h.crc || h.version))) continue;
            if (!best.magic || (int32_t)(h.gen-best.gen) > 0) { best = h; sector = s; }
        }
        if (best.gen > library.revision) library.revision = best.gen;
        if (!best.id) continue;
        StoreEntry *e = &library.entries[i];
        *e = (StoreEntry){.id=best.id, .version=best.version, .generation=best.gen,
                          .file_crc=best.crc, .size=best.size, .legacy=1};
        library.owner[sector] = i+1;
        if (best.size > STORE_PAYLOAD-256) library.owner[sector+1] = i+1;
        if (store_read(store_addr(sector)+256+40, e->name, sizeof e->name)) return FX_IO;
    }
    return FX_OK;
}

static unsigned store_mount(void)
{
    store_ready = 0;
    directory_bank = -1;
    memset(&library, 0, sizeof library);
    memset(store_damaged, 0, sizeof store_damaged);
    for (unsigned b = 0; b < 2; ++b) {
        StoreDirectory d;
        if (store_read(store_addr(b), &d, sizeof d)) return FX_IO;
        if (d.magic != STORE_MAGIC || d.revision != ~d.inverse || d.checksum != store_checksum(&d)) continue;
        if (directory_bank < 0 || (int32_t)(d.revision-library.revision) > 0) {
            library = d;
            directory_bank = b;
        }
    }
    if (directory_bank < 0 && store_import()) return FX_IO;
    store_ready = 1;
    return FX_OK;
}

static unsigned store_verify(unsigned addr, const uint8_t *expected, unsigned n)
{
    uint8_t page[256];
    while (n) {
        unsigned count = n < sizeof page ? n : sizeof page;
        if (store_read(addr, page, count)) return FX_IO;
        if (memcmp(expected, page, count)) return FX_DAMAGED;
        addr += count;
        expected += count;
        n -= count;
    }
    return FX_OK;
}

static unsigned store_file(unsigned slot, uint8_t *dest, const uint8_t *compare)
{
    const StoreEntry *e = &library.entries[slot];
    unsigned pos = 0;
    if (!e->id || e->size < 68 || e->size > FX_CAPACITY) return FX_DAMAGED;
    for (unsigned s = 2; s < STORE_SECTORS && pos < e->size; ++s) {
        if (library.owner[s] != slot+1) continue;
        unsigned skip = e->legacy && !pos ? 256 : 0;
        unsigned n = STORE_PAYLOAD - skip;
        if (n > e->size-pos) n = e->size-pos;
        unsigned addr = store_addr(s) + skip;
        if (compare) {
            unsigned rc = store_verify(addr, compare+pos, n);
            if (rc) return rc;
        } else if (store_read(addr, dest+pos, n)) return FX_IO;
        pos += n;
    }
    if (pos != e->size) return FX_DAMAGED;
    if (!compare && (fx_validate(dest,pos) || fx_u32(dest+12) != e->id ||
        fx_u32(dest+16) != e->version || fx_u32(dest+pos-4) != e->file_crc)) return FX_DAMAGED;
    return FX_OK;
}

// Program the inactive directory body and read it back before sealing its magic.
static unsigned store_commit(StoreDirectory *next)
{
    unsigned bank = directory_bank == 0 ? 1 : 0;
    unsigned addr = store_addr(bank);
    next->magic = UINT32_MAX;
    next->inverse = ~next->revision;
    next->checksum = store_checksum(next);
    if (store_erase(addr) || store_program(addr+4, (uint8_t *)next+4, sizeof *next-4) ||
        store_verify(addr, (uint8_t *)next, sizeof *next)) return FX_IO;
    next->magic = STORE_MAGIC;
    if (store_program(addr, &next->magic, 4) || store_verify(addr, (uint8_t *)next, 4)) return FX_IO;
    library = *next;
    directory_bank = bank;
    store_ready = 1;
    return FX_OK;
}

static unsigned store_change(uint32_t id, const uint8_t *file, unsigned size, uint32_t generation)
{
    if (!store_ready || !id) return FX_IO;
    unsigned slot = STORE_SLOTS;
    for (unsigned i = 0; i < STORE_SLOTS; ++i) {
        if (library.entries[i].id == id) { slot = i; break; }
        if (!library.entries[i].id && slot == STORE_SLOTS) slot = i;
    }
    if (slot == STORE_SLOTS) return file ? FX_FULL : FX_OK;
    const StoreEntry *old = &library.entries[slot];
    if (!file && !old->id) return FX_OK;
    if (!file && old->generation != generation) return FX_ORDER;
    if (file && old->id && old->size == size && old->file_crc == fx_u32(file+size-4)) {
        unsigned rc = store_file(slot, NULL, file);
        if (rc != FX_DAMAGED) return rc;
    }

    StoreDirectory next = library;
    ++next.revision;
    StoreEntry *e = &next.entries[slot];
    *e = (StoreEntry){0};
    for (unsigned s = 2; s < STORE_SECTORS; ++s)
        if (next.owner[s] == slot+1) next.owner[s] = 0;
    if (file) {
        *e = (StoreEntry){.id=id, .version=fx_u32(file+16), .generation=next.revision,
                          .size=size, .file_crc=fx_u32(file+size-4)};
        memcpy(e->name, file+40, sizeof e->name);
        unsigned needed = (size+STORE_PAYLOAD-1)/STORE_PAYLOAD;
        // Preserve all legacy headers until the very first new directory is sealed.
        unsigned limit = directory_bank < 0 ? (0x80000-M6_STORE_LO)/M6_SECTOR : STORE_SECTORS;
        for (unsigned s = 2; s < limit && needed; ++s) {
            if (library.owner[s]) continue;
            next.owner[s] = slot+1;
            --needed;
        }
        if (needed) return FX_FULL;
    }
    store_ready = 0;
    unsigned pos = 0;
    for (unsigned s = 2; s < STORE_SECTORS && pos < size; ++s) {
        if (next.owner[s] != slot+1) continue;
        unsigned addr = store_addr(s), n = size-pos;
        if (n > STORE_PAYLOAD) n = STORE_PAYLOAD;
        if (store_erase(addr) || store_program(addr, file+pos, n) ||
            store_verify(addr, file+pos, n)) return FX_IO;
        pos += n;
    }
    unsigned rc = store_commit(&next);
    if (!rc) store_damaged[slot] = 0;
    return rc;
}
