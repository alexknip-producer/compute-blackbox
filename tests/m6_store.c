// SPDX-License-Identifier: GPL-3.0-only
#include <zlib.h>
#include "m5_pedal.c"

static uint8_t before[sizeof nor], first[FX_CAPACITY], second[FX_CAPACITY];
static unsigned first_size, effect_id;
static void seed(unsigned id, unsigned version, uint8_t *file, unsigned n)
{
    ota_wr32(file+12, id);
    ota_wr32(file+16, version);
    ota_wr32(file+n-4, crc32(0,file,n-4));
    assert(!fx_validate(file,n));
}

static void cuts(uint8_t *update, unsigned n, int had_entry)
{
    memcpy(before, nor, sizeof nor);
    unsigned generation = catalog[0].head.generation;
    mutations = 0;
    assert(store_change(effect_id, update, n, generation) == FX_OK);
    unsigned operations = mutations;
    assert(operations >= 4);
    for (cut_at = 1; cut_at <= operations; ++cut_at) {
        for (fraction = 0; fraction < 4; ++fraction) {
            memcpy(nor, before, sizeof nor);
            assert(store_mount() == FX_OK);
            mutations = 0;
            assert(store_change(effect_id, update, n, generation) == FX_IO);
            assert(store_mount() == FX_OK);
            StoreEntry *e = catalog;
            int new_copy = cut_at == operations && fraction == 3;
            if ((new_copy && !update) || (!new_copy && !had_entry)) assert(!e->head.id);
            else {
                assert(!e->damaged && e->head.id == effect_id);
                assert(store_read_file(0, e) == FX_OK);
                unsigned expected_size = new_copy ? n : first_size;
                assert(e->head.size == expected_size);
                assert(!memcmp(store_readback, new_copy ? update : first, expected_size));
            }
            assert(!memcmp(before,nor,M6_STORE_LO));
            // Slots 2..4 and all protected bytes remain identical.
            unsigned next_slot = store_base(1,0);
            assert(!memcmp(before+next_slot,nor+next_slot,sizeof nor-next_slot));
        }
    }
    printf("PASS: %u NOR operations x 4 torn-write patterns (%s)\n",
           operations, !had_entry ? "first install" : update ? "replace full-size module" : "remove");
    cut_at = 0;
    memcpy(nor,before,sizeof nor);
    assert(!store_mount());
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    first_size = fread(first,1,sizeof first,f);
    assert(!fclose(f) && !fx_validate(first,first_size));
    effect_id = fx_u32(first+12);
    for (unsigned i = 0; i < sizeof nor; ++i) nor[i] = (uint8_t)(0x73 + 7*i);
    paused = store_supported = 1;
    assert(!store_mount() && !store_boot_read());
    cuts(first, first_size, 0);
    assert(!store_change(effect_id, first, first_size, 0));
    assert(store_boot_read() == first_size && !memcmp(store_readback,first,first_size));
    unsigned count = mutations;
    assert(!store_change(effect_id, first, first_size, 0) && count == mutations);

    // This NOR fixture is consumed by the actual two-step FWSC update test.
    f = fopen(argv[2], "wb");
    assert(f && fwrite(nor+M6_STORE_LO,1,M6_STORE_HI-M6_STORE_LO,f) == M6_STORE_HI-M6_STORE_LO);
    assert(!fclose(f));

    memcpy(second,first,first_size);
    ota_wr32(second+8,FX_CAPACITY);
    ota_wr16(second+28,FX_CAPACITY - FX_HEADER - second[32]*FX_PARAM_SIZE - 4);
    for (unsigned i=1; i<=STORE_SLOTS; ++i) {
        seed(effect_id+i, 2, second, FX_CAPACITY);
        unsigned status = store_change(effect_id+i, second, FX_CAPACITY, 0);
        assert(status == (i==STORE_SLOTS ? FX_FULL : FX_OK));
    }
    // Populate both copies before cutting erases, including a still-sealed old copy.
    seed(effect_id, 2, second, FX_CAPACITY);
    assert(!store_change(effect_id, second, FX_CAPACITY, 0));
    assert(!store_change(effect_id, first, first_size, 0));
    cuts(second, FX_CAPACITY, 1);
    cuts(NULL, 0, 1);
    unsigned gen = catalog[0].head.generation;
    assert(store_change(effect_id, NULL, 0, gen-1) == FX_ORDER);
    assert(!store_change(effect_id, NULL, 0, gen));
    count = mutations;
    assert(!store_change(effect_id, NULL, 0, gen) && mutations == count);
    assert(!store_change(effect_id, first, first_size, 0));
    unsigned base = store_base(0,catalog[0].bank);
    nor[base+DATA_START+50] ^= 1;
    assert(!store_mount() && catalog[0].damaged);
    assert(!store_change(effect_id, first, first_size, 0) && !catalog[0].damaged);
    fail_read = 1;
    assert(!store_boot_read() && !store_ready && store_change(effect_id, NULL, 0, 0)==FX_IO);
    fail_read = 0;
    assert(store_boot_read()==first_size);
    puts("PASS: directory capacity, retry, repair, read error and protected ranges");
}
