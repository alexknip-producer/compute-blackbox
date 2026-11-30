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
    unsigned generation = library.entries[0].generation;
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
            StoreEntry *e = library.entries;
            int new_copy = cut_at == operations && fraction == 3;
            if ((new_copy && !update) || (!new_copy && !had_entry)) assert(!e->id);
            else {
                assert(!store_damaged[0] && e->id == effect_id);
                assert(store_file(0,fx_transfer,NULL) == FX_OK);
                unsigned expected_size = new_copy ? n : first_size;
                assert(e->size == expected_size);
                assert(!memcmp(fx_transfer, new_copy ? update : first, expected_size));
            }
            assert(!memcmp(before,nor,M6_STORE_LO));
            assert(!memcmp(before+M6_STORE_HI,nor+M6_STORE_HI,sizeof nor-M6_STORE_HI));
        }
    }
    printf("PASS: %u NOR operations x 4 torn-write patterns (%s)\n",
           operations, !had_entry ? "first install" : update ? "replace multi-sector module" : "remove");
    cut_at = 0;
    memcpy(nor,before,sizeof nor);
    assert(!store_mount());
}

int main(int argc, char **argv)
{
    assert(argc == 4);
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
    assert(store_boot_read() == first_size && !memcmp(fx_transfer,first,first_size));
    unsigned count = mutations;
    assert(!store_change(effect_id, first, first_size, 0) && count == mutations);

    f = fopen(argv[3], "rb");
    assert(f);
    unsigned fold_size = fread(second,1,sizeof second,f);
    assert(!fclose(f) && fold_size > 4096 && !fx_validate(second,fold_size));
    unsigned fold_id = fx_u32(second+12);
    assert(!store_change(fold_id, second, fold_size, 0));
    // This NOR fixture is consumed by the actual two-step FWSC update test.
    f = fopen(argv[2], "wb");
    assert(f && fwrite(nor+M6_STORE_LO,1,M6_STORE_HI-M6_STORE_LO,f) == M6_STORE_HI-M6_STORE_LO);
    assert(!fclose(f));

    assert(!store_change(fold_id,NULL,0,library.entries[1].generation));
    memcpy(second,first,first_size);
    ota_wr32(second+8,FX_CAPACITY);
    ota_wr16(second+28,FX_CAPACITY - FX_HEADER - second[32]*FX_PARAM_SIZE - 4);
    // A maximum-size object spans eighteen sectors. Test both ends of the capacity range.
    for (unsigned i = 1; i <= 5; ++i) {
        seed(effect_id+i, 2, second, FX_CAPACITY);
        assert(store_change(effect_id+i, second, FX_CAPACITY, 0) == (i == 5 ? FX_FULL : FX_OK));
        if (i < 5) assert(!store_file(i, fx_transfer, NULL) && !memcmp(fx_transfer,second,FX_CAPACITY));
    }
    for (unsigned i = 1; i < 5; ++i)
        assert(!store_change(effect_id+i, NULL, 0, library.entries[i].generation));
    for (unsigned i = 1; i <= STORE_SLOTS; ++i) {
        memcpy(second, first, first_size);
        seed(effect_id+i, 2, second, first_size);
        assert(store_change(effect_id+i, second, first_size, 0) == (i == STORE_SLOTS ? FX_FULL : FX_OK));
    }
    for (unsigned i = 1; i < STORE_SLOTS; ++i)
        assert(!store_change(effect_id+i, NULL, 0, library.entries[i].generation));
    unsigned n = 8532;
    ota_wr32(second+8,n);
    ota_wr16(second+28,n - FX_HEADER - second[32]*FX_PARAM_SIZE - 4);
    seed(effect_id, 2, second, n);
    cuts(second, n, 1);
    cuts(NULL, 0, 1);
    unsigned gen = library.entries[0].generation;
    assert(store_change(effect_id, NULL, 0, gen-1) == FX_ORDER);
    assert(!store_change(effect_id, NULL, 0, gen));
    count = mutations;
    assert(!store_change(effect_id, NULL, 0, gen) && mutations == count);
    assert(!store_change(effect_id, first, first_size, 0));
    model_damage();
    assert(!store_boot_read() && store_damaged[0]);
    assert(!store_change(effect_id, first, first_size, 0) && !store_damaged[0]);
    fail_read = 1;
    assert(!store_boot_read() && !store_ready && store_change(effect_id, NULL, 0, 0)==FX_IO);
    fail_read = 0;
    assert(store_boot_read()==first_size);
    // Seed the exact 971 sealed header and split payload across a sector boundary.
    memset(nor+M6_STORE_LO, 0xff, M6_STORE_HI-M6_STORE_LO);
    memcpy(second, first, first_size);
    ota_wr32(second+8,4096);
    ota_wr16(second+28,4096 - FX_HEADER - second[32]*FX_PARAM_SIZE - 4);
    seed(effect_id, 2, second, 4096);
    uint32_t old[8] = {LEGACY_MAGIC, 17, ~17u, effect_id, 2, 4096, fx_u32(second+4092)};
    old[7] = ota_crc16((uint8_t *)old+4,24,0);
    memcpy(nor+0x82000,old,sizeof old);
    memcpy(nor+0x82100,second,3584);
    memcpy(nor+0x83000,second+3584,512);
    assert(store_boot_read() == 4096 && !memcmp(fx_transfer,second,4096));
    seed(effect_id+1, 3, first, first_size);
    assert(!store_change(effect_id+1,first,first_size,0));
    assert(store_boot_read() == 4096 && !memcmp(fx_transfer,second,4096));
    assert(!store_file(1,fx_transfer,NULL) && !memcmp(fx_transfer,first,first_size));
    puts("PASS: 971 migration, sector allocation, full library, retry, repair and protected ranges");
}
