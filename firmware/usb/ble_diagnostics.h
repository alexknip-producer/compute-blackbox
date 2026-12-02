// SPDX-License-Identifier: GPL-3.0-only
// Keep the frozen report and its stack frame out of unrelated USB commands.
static __attribute__((noinline)) int bt_diagnostic_exchange(const uint8_t *p)
{
    uint8_t reply[8+34*4];
    memcpy(reply,p,7);
    unsigned n=8;
    // Page 1 freezes a transaction. The linker keeps this RAM outside the radio reset arena.
    static struct {
        BtRunDiagnostic run;
        BtTrace live, prior;
        BtCrash crash;
        BtRollback boot;
        BtCpu cpu, previous_cpu;
    } report __attribute__((section(".ble.report")));
    static uint32_t token;
    unsigned page_id=fx_u16(p+5);
    if (page_id>=3) {
        const void *pages[]={&report.live,&report.cpu,&report.crash,&report.prior,&report.previous_cpu,&report.boot};
        const uint8_t sizes[]={sizeof(BtTrace),sizeof(BtCpu),sizeof(BtCrash),sizeof(BtTrace),sizeof(BtCpu),sizeof(BtRollback)};
        _Static_assert(sizeof(BtCpu)<=sizeof reply-8 && sizeof(BtCrash)<=sizeof reply-8 &&
                       sizeof(BtTrace)<=sizeof reply-8 && sizeof(BtRollback)<=sizeof reply-8,"BLE crash pages");
        reply[7]=FX_ORDER;
        if (fx_u32(p+1)==token) {
            unsigned size=sizes[page_id-3];
            memcpy(reply+n,pages[page_id-3],size); // pi32v2 little-endian uint32_t fields
            n+=size;
            reply[7]=FX_OK;
        }
        ota_send_msg(FX_REPLY,reply,n);
        return 1;
    }
    if (fx_u16(p+5)==2) {
        reply[7]=FX_ORDER;
        if (fx_u32(p+1)==token) {
            uint32_t run[]={report.run.zero_end,report.run.adv_starts,report.run.adv_events,
                report.run.event_irq,report.run.rx_irq,report.run.conn_events,report.run.guard_samples,
                report.run.head,report.run.middle,report.run.tail,report.run.fault,report.run.calibration,
                report.run.probes,report.run.coarse_bank,report.run.rows,report.run.divider,report.run.bank,
                report.run.lut_words,report.run.elapsed_us,report.run.lut_source};
            _Static_assert(8+sizeof run+sizeof report.run.thresholds<=sizeof reply,"BLE runtime reply size");
            for (unsigned i=0;i<sizeof run/sizeof *run;++i,n+=4) ota_wr32(reply+n,run[i]);
            memcpy(reply+n,report.run.thresholds,sizeof report.run.thresholds);
            n+=sizeof report.run.thresholds;
            reply[7]=FX_OK;
        }
        ota_send_msg(FX_REPLY,reply,n);
        return 1;
    }
    BtDiagnostic d;
    if (fx_u16(p+5)==1) {
        bt_radio_run_diagnostic(&report.run,&d,&report.live,&report.crash,&report.prior,&report.boot);
        fm1_irq_off();
        report.cpu=bt_cpu_read();
        fm1_irq_on();
        report.cpu.reset_p33=fm1_boot.p3_rst;
        report.cpu.reset_soc=fm1_boot.rst_src;
        report.cpu.watchdog=fm1_boot.wdt_con;
        report.previous_cpu=bt_cpu.valid==BT_ACTIVE_COOKIE ? bt_cpu.prior : (BtCpu){0};
        token=fx_u32(p+1);
    } else bt_radio_diagnostic(&d);
    uint32_t words[]={bt.mode,bt.failure,d.step,d.group,d.op,d.address,d.vm_base,
                      d.vm_mask,d.expected,d.observed,d.vco_steps,d.vco_found,d.vco_band,d.comparator};
    reply[7]=FX_OK;
    for (unsigned i=0;i<sizeof words/sizeof *words;++i,n+=4) ota_wr32(reply+n,words[i]);
    if (fx_u16(p+5)==1) {
        uint32_t extra[]={d.samples|12u,d.pll_target,d.base_target,d.end_target,d.end_written,
                          d.pll_final,d.base_final,d.end_final,d.guard_head,d.guard_tail,
                          d.bands[0],d.bands[1],d.t34_final};
        _Static_assert(8+sizeof words+sizeof extra+sizeof d.probes<=sizeof reply,"BLE reply size");
        for (unsigned i=0;i<sizeof extra/sizeof *extra;++i,n+=4) ota_wr32(reply+n,extra[i]);
        for (unsigned i=0;i<7;++i,n+=4) ota_wr32(reply+n,d.probes[i]);
    }
    ota_send_msg(FX_REPLY,reply,n);
    return 1;
}
