// SPDX-License-Identifier: GPL-3.0-only
#if COMPUTE_M7
#include "storage_management.h"
#endif
static int store_service(const uint8_t *p, unsigned decoded)
{
    static uint8_t last_activation[17];
#if COMPUTE_BLE
    uint8_t reply[8 + 34 * 4]; // Extended Bluetooth diagnostic.
#else
    uint8_t reply[8 + 33 * 4]; // Four catalog entries.
#endif
    if (p[0] != FX_ACTIVATE && p[0] != FX_LIST) last_activation[0] = 0;
    memcpy(reply, p, 7);
    unsigned n = 8;
#if COMPUTE_M7
    if ((p[0]>=STORAGE_INFO && p[0]<=STORAGE_PREFS && p[0]!=STORAGE_CHECK_FILE) || p[0]==STORAGE_WORK_INFO || p[0]==STORAGE_WORK_READ || p[0]==STORAGE_WORK_LOAD) {
        unsigned size=0;
        reply[7]=p[0]==STORAGE_PRESET ? llp_exchange(p,decoded-7,reply+8,&size) :
                             storage_exchange(p,decoded-7,reply+8,&size);
        ota_send_msg(FX_REPLY,reply,8+size);
        return 1;
    }
#if COMPUTE_BLE
    if (p[0]==58 && decoded==14 && fx_u32(p+1) && fx_u16(p+5)<=2) {
        // Freeze both pages for this manual request. Reading page 2 never touches MMIO.
        static BtRunDiagnostic snapshot __attribute__((section(".ble.core")));
        static uint32_t token;
        if (fx_u16(p+5)==2) {
            reply[7]=FX_ORDER;
            if (fx_u32(p+1)==token) {
                uint32_t run[]={snapshot.zero_end,snapshot.adv_starts,snapshot.adv_events,
                    snapshot.event_irq,snapshot.rx_irq,snapshot.conn_events,snapshot.guard_samples,
                    snapshot.head,snapshot.middle,snapshot.tail,snapshot.fault,snapshot.calibration,
                    snapshot.probes,snapshot.coarse_bank,snapshot.rows,snapshot.divider,snapshot.bank,
                    snapshot.lut_words,snapshot.elapsed_us,snapshot.lut_source};
                _Static_assert(8+sizeof run+sizeof snapshot.thresholds<=sizeof reply,"BLE runtime reply size");
                for (unsigned i=0;i<sizeof run/sizeof *run;++i,n+=4) ota_wr32(reply+n,run[i]);
                memcpy(reply+n,snapshot.thresholds,sizeof snapshot.thresholds);
                n+=sizeof snapshot.thresholds;
                reply[7]=FX_OK;
            }
            ota_send_msg(FX_REPLY,reply,n);
            return 1;
        }
        BtDiagnostic d;
        if (fx_u16(p+5)==1) {
            bt_radio_run_diagnostic(&snapshot,&d);
            token=fx_u32(p+1);
        } else bt_radio_diagnostic(&d);
        uint32_t words[]={bt.mode,bt.failure,d.step,d.group,d.op,d.address,d.vm_base,
                          d.vm_mask,d.expected,d.observed,d.vco_steps,d.vco_found,d.vco_band,d.comparator};
        reply[7]=FX_OK;
        for (unsigned i=0;i<sizeof words/sizeof *words;++i,n+=4) ota_wr32(reply+n,words[i]);
        if (fx_u16(p+5)==1) {
            uint32_t extra[]={d.samples|4u,d.pll_target,d.base_target,d.end_target,d.end_written,
                              d.pll_final,d.base_final,d.end_final,d.guard_head,d.guard_tail,
                              d.bands[0],d.bands[1],d.t34_final};
            _Static_assert(8+sizeof words+sizeof extra+sizeof d.probes<=sizeof reply,"BLE reply size");
            for (unsigned i=0;i<sizeof extra/sizeof *extra;++i,n+=4) ota_wr32(reply+n,extra[i]);
            for (unsigned i=0;i<7;++i,n+=4) ota_wr32(reply+n,d.probes[i]);
        }
        ota_send_msg(FX_REPLY,reply,n);
        return 1;
    }
#endif
    if (p[0]==SPL_STATS && decoded==14 && fx_u32(p+1) && !fx_u16(p+5)) {
        fm1_irq_off();
        unsigned stats[]={spl.peak/FM1_TICKS_PER_US,spl.overruns,spl.misses,spl.drops,
                          spl.long_on,spl.bound,spl.due_ticks/FM1_TICKS_PER_US,
                          dma_meter.peak/FM1_TICKS_PER_US,active_mode>=0 ? dma.stats->faults : 0};
        fm1_irq_on();
        reply[7]=FX_OK;
        for (unsigned i=0;i<sizeof stats/sizeof stats[0];++i,n+=4) ota_wr32(reply+n,stats[i]);
        ota_send_msg(FX_REPLY,reply,n);
        return 1;
    }
    if (p[0]>=CP_STATE && p[0]<=CP_ACTION) {
        // Reserve a complete worst-case ACK before executing a gesture. Only
        // foreground enqueues here and the USB IRQ can only free more space.
        enum { wire_bytes=2+((7+8+CP_PLAY_BYTES)*8+6)/7, packets=(wire_bytes+2)/3 };
        if (!usb.config || so_w-so_r>SXQ-packets) return 1;
    }
    if ((p[0]>=ED_STATE && p[0]<=CP_ACTION) || p[0]==ED_MICRO) {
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
        reply[n++] = COMPUTE_M7 ? 255 : 1; // wet, split IR, packed and host controls, IR removal, preset colors, Copilot, dry/wet levels
#if COMPUTE_M7
        reply[n++] = 1; // live editor protocol
        reply[n++] = 255; // tails, overclock, pitch, clock, attack retrig, sequence bank
        reply[n++] = 255; // managed MIDI voice, long tap mute, micro presets, descriptor metadata, raw input, snapshot32, working preset, MIDI I/O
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
    if ((p[0] == FX_LIST || (COMPUTE_M7 && p[0]==IR_LIST)) && decoded == 14 && fx_u32(p+1)) {
        reply[7] = store_ready ? FX_OK : FX_IO;
        if (store_ready) {
            unsigned skip = fx_u16(p+5);
            for (unsigned i = 0; i < STORE_SLOTS && n + 33 <= sizeof reply; ++i) {
                const StoreEntry *e = &library.entries[i];
                if (!e->id || e->kind!=(p[0]==IR_LIST ? STORE_IR : STORE_FX)) continue;
                if (skip) { --skip; continue; }
                ota_wr32(reply+n, p[0]==IR_LIST ? e->id-1 : e->id);
                ota_wr32(reply+n+4, e->version);
                ota_wr32(reply+n+8, e->generation);
                reply[n+12] = store_damaged[i];
                memcpy(reply+n+13, e->name, 20);
                n += 33;
            }
        }
#if COMPUTE_M7
    } else if (p[0] == IR_REMOVE && decoded == 22 && fx_u32(p+1) && !fx_u16(p+5)) {
        reply[7] = store_edit_ir(fx_u32(p+7), NULL, 0, fx_u32(p+11));
#endif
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
