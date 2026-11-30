// SPDX-License-Identifier: GPL-3.0-only
#include "m6_store.h"

static int store_supported;
static int store_pause_audio(void);
static void store_resume_audio(int mode);

// Read with the amplifier and ALNK stopped. Bind the buffered copy only
// after the DMA16 workload can pass normal M5 admission.
static unsigned store_boot_read(void)
{
    if (!store_supported || store_mount()) return 0;
    for (unsigned i = 0; i < STORE_SLOTS; ++i) {
        if (!catalog[i].head.id || catalog[i].damaged) continue;
        if (!store_read_file(i, &catalog[i])) return catalog[i].head.size;
    }
    return 0;
}
static void store_boot_play(unsigned n)
{
    if (n && !fx_install(store_readback, n, 0, 0)) panel_effect_open(0);
}

static unsigned store_edit(uint32_t id, uint8_t *file, unsigned size, uint32_t generation)
{
    if (!store_supported) return FX_IO;
    if (file) {
        unsigned rc = fx_validate(file, size);
        if (rc) return rc;
    }
    int mode = store_pause_audio();
    if (mode == -2) return FX_MODE;
    unsigned rc = store_ready ? FX_OK : store_mount();
    if (!rc) rc = store_change(id, file, size, generation);
    store_resume_audio(mode);
    if (rc) return rc;
    if (file) {
        // Persistence succeeds even if live workload admission is unavailable.
        if (!fx_install(file, size, 0, 0)) panel_effect_open(0);
    } else {
        FxSetup next = fx_live;
        for (unsigned i = 0; i < FX_SLOTS; ++i) {
            if (next.slot[i] && fx_u32(next.slot[i]->image+12) == id) {
                next.slot[i] = 0;
                next.enabled &= ~(1u << i);
            }
        }
        if (!fx_publish(&next) && !next.slot[fx_selected]) {
            if (next.slot[fx_selected ^ 1]) panel_effect_open(fx_selected ^ 1);
            else { service = GATE_SERVICE; panel_home(); }
        }
    }
    return FX_OK;
}
