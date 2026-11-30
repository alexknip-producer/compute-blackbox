// SPDX-License-Identifier: GPL-3.0-only
// A catalog entry owns two 8 KiB copies. Only the last four-byte program
// publishes a generation. All offsets are physical, all metadata is LE32.
#include "m6_layout.h"
enum { STORE_SLOTS = 4, COPY_SIZE = 2 * M6_SECTOR, DATA_START = 256,
       FIRST_BYTES = M6_SECTOR - 256 - DATA_START, STORE_MAGIC = 0x3646584c,
       FX_FULL = 7, FX_IO, FX_DAMAGED };
_Static_assert(STORE_SLOTS * 2 * COPY_SIZE == M6_STORE_HI - M6_STORE_LO, "store geometry");
typedef struct {
    uint32_t magic, generation, inverse, id, version, size, file_crc, header_crc;
} StoreHead;
_Static_assert(sizeof(StoreHead) == 32, "disk format");
typedef struct {
    StoreHead head;
    unsigned bank, damaged;
    uint8_t name[20];
} StoreEntry;
static StoreEntry catalog[STORE_SLOTS];
static int store_ready;
static uint8_t store_readback[FX_CAPACITY];

static int store_read(uint32_t addr, void *p, unsigned n);
static int store_program(uint32_t addr, const void *p, unsigned n);
static int store_erase(uint32_t addr);

static unsigned store_base(unsigned slot, unsigned bank)
{
    return M6_STORE_LO + (2 * slot + bank) * COPY_SIZE;
}

static uint32_t ota_crc16(const uint8_t *p, uint32_t n, uint32_t c);

static uint32_t store_head_crc(const StoreHead *h)
{
    return ota_crc16((const uint8_t *)h+4, sizeof *h - 8, 0);
}

static int store_valid(const StoreHead *h)
{
    if (h->magic != STORE_MAGIC || h->generation != ~h->inverse ||
        h->header_crc != store_head_crc(h)) return 0;
    if (!h->id) return !h->size && !h->version && !h->file_crc;
    return h->version && h->size >= FX_HEADER+4 && h->size <= FX_CAPACITY;
}

// Keep every sector's last page clear of LLFX data (SPL update record scan).
static int store_file_io(unsigned base, uint8_t *file, unsigned n, int write)
{
    unsigned first = n < FIRST_BYTES ? n : FIRST_BYTES;
    unsigned addr = base + DATA_START;
    while (n) {
        int rc = write ? store_program(addr, file, first) : store_read(addr, file, first);
        if (rc) return rc;
        file += first;
        n -= first;
        addr = base + M6_SECTOR;
        first = n;
    }
    return 0;
}

static unsigned store_read_file(unsigned slot, const StoreEntry *e)
{
    const StoreHead *h = &e->head;
    if (store_file_io(store_base(slot, e->bank), store_readback, h->size, 0)) return FX_IO;
    unsigned rc = fx_validate(store_readback, h->size);
    if (rc || h->id != fx_u32(store_readback+12) || h->version != fx_u32(store_readback+16) ||
        h->file_crc != fx_u32(store_readback+h->size-4)) return FX_DAMAGED;
    return FX_OK;
}

static int store_mount(void)
{
    store_ready = 0;
    memset(catalog, 0, sizeof catalog);
    for (unsigned i = 0; i < STORE_SLOTS; ++i) {
        StoreEntry *e = &catalog[i];
        for (unsigned b = 0; b < 2; ++b) {
            StoreHead h;
            if (store_read(store_base(i,b), &h, sizeof h)) return FX_IO;
            if (store_valid(&h) && (!e->head.magic || h.generation == e->head.generation + 1u)) {
                e->head = h;
                e->bank = b;
            }
        }
        if (!e->head.id) continue;
        unsigned rc = store_read_file(i, e);
        if (rc == FX_IO) return rc;
        e->damaged = rc != FX_OK;
        if (!rc) memcpy(e->name, store_readback+40, sizeof e->name);
    }
    store_ready = 1;
    return FX_OK;
}

// Caller validates incoming LLFX before muting. NULL file commits a tombstone.
static unsigned store_change(uint32_t id, uint8_t *file, unsigned n, uint32_t generation)
{
    if (!store_ready || !id) return FX_IO;
    unsigned slot = STORE_SLOTS, empty = STORE_SLOTS;
    for (unsigned i = 0; i < STORE_SLOTS; ++i) {
        if (catalog[i].head.id == id) { slot = i; break; }
        if (!catalog[i].head.id && empty == STORE_SLOTS) empty = i;
    }
    if (slot == STORE_SLOTS) {
        if (!file) return FX_OK;
        if (empty == STORE_SLOTS) return FX_FULL;
        slot = empty;
    }
    StoreEntry *e = &catalog[slot];
    if (!file && e->head.generation != generation) return FX_ORDER;
    if (file && e->head.id == id && e->head.size == n && !e->damaged) {
        unsigned rc = store_read_file(slot, e);
        if (rc == FX_IO) return rc;
        if (!rc && !memcmp(file, store_readback, n)) return FX_OK;
    }
    unsigned bank = e->head.magic ? e->bank ^ 1u : 0;
    unsigned base = store_base(slot, bank);
    StoreHead next = {.magic = STORE_MAGIC, .generation = e->head.generation + 1};
    next.inverse = ~next.generation;
    if (file) {
        next.id = id;
        next.version = fx_u32(file+16);
        next.size = n;
        next.file_crc = fx_u32(file+n-4);
    }
    next.header_crc = store_head_crc(&next);
    // On any ambiguous I/O completion the next mutation must remount.
    store_ready = 0;
    if (store_erase(base) || store_erase(base+M6_SECTOR)) return FX_IO;
    StoreHead check;
    if (store_read(base, &check, sizeof check) || check.magic != UINT32_MAX) return FX_IO;
    if (file && (store_file_io(base, file, n, 1) ||
                 store_file_io(base, store_readback, n, 0) ||
                 memcmp(file, store_readback, n) || fx_validate(store_readback, n))) return FX_IO;
    if (store_program(base+4, (const uint8_t *)&next+4, sizeof next-4) ||
        store_read(base, &check, sizeof check) || check.magic != UINT32_MAX ||
        memcmp((const uint8_t *)&check+4, (const uint8_t *)&next+4, sizeof next-4)) return FX_IO;
    if (store_program(base, &next.magic, 4) || store_read(base, &check, sizeof check) ||
        memcmp(&next, &check, sizeof next)) return FX_IO;
    *e = (StoreEntry){.head = next, .bank = bank};
    if (file) memcpy(e->name, file+40, sizeof e->name);
    store_ready = 1;
    return FX_OK;
}
