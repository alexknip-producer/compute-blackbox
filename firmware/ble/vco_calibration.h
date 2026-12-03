// SPDX-License-Identifier: GPL-3.0-only
// BlackBox_023 XIP 0203da22..0203dc32 (divider, bank, latch, transition table).
enum { BT_CAL_NONE, BT_CAL_VALID, BT_CAL_FLAT, BT_CAL_INVALID, BT_CAL_LIMIT, BT_CAL_CLOCK };
static struct { uint32_t start, edge, settle; } cal;

static int bt_cal_wait(unsigned us)
{
    uint32_t start=fm1_ticks();
    for (unsigned left=64u*us+32u;left;--left)
        if (fm1_ticks()-start>=us*FM1_TICKS_PER_US) return 1;
    fm1_ble_rf_stat.bad_op=0x8du; // Stop the RF interpreter before its next timer delay.
    trace.reject=3;
    radio.run.calibration=BT_CAL_CLOCK;
    return 0;
}

static int bt_vco_latch(void)
{
    FM1_WL_VCO_BAND&=~(1u<<16);
    FM1_WL_VCO_BAND&=~(1u<<18);
    FM1_WL_VCO_EN&=~(1u<<24);
    if (!bt_cal_wait(cal.edge)) return 0;
    FM1_WL_VCO_BAND|=1u<<16;
    if (!bt_cal_wait(cal.edge)) return 0;
    FM1_WL_VCO_EN|=1u<<24;
    FM1_WL_VCO_BAND|=1u<<18;
    return bt_cal_wait(cal.settle);
}

static void bt_vco_select(unsigned bank,unsigned divider)
{
    FM1_WL_VCO_FINE=(FM1_WL_VCO_FINE&~(255u<<5))|(divider<<5);
    FM1_WL_VCO_BAND=(FM1_WL_VCO_BAND&~(127u<<19))|(bank<<19);
}

// Return comparator bits [18:17], or -1 on a bounded measurement failure.
static int bt_vco_measure(unsigned bank,unsigned divider)
{
    trace.bank=bank;
    trace.divider=divider;
    if (radio.run.probes>=512 || fm1_ticks()-cal.start>=60000u*FM1_TICKS_PER_US) {
        trace.reject=radio.run.probes>=512 ? 1 : 2;
        radio.run.calibration=BT_CAL_LIMIT;
        return -1;
    }
    bt_vco_select(bank,divider);
    if (!bt_vco_latch()) return -1;
    FM1_WL_CAL_START=(FM1_WL_CAL_START&0x0fffffffu)|(1u<<28);
    for (unsigned i=0;i<8;i++) FM1_WL_CAL_STROBE=1;
    FM1_WL_CAL_STROBE=0;
    ++radio.run.probes;
    trace.comparator=BT_VCO_RESULT();
    unsigned flags=(trace.comparator>>17)&3u;
    if (flags==3) { trace.reject=4; radio.run.calibration=BT_CAL_INVALID; return -1; }
    return flags;
}

static unsigned bt_vco_bank(unsigned divider)
{
    unsigned i=0;
    // V23 reads the coarse top as table byte 47 on the final comparison.
    while (i<47 && radio.run.thresholds[i+1]<=divider) ++i;
    return radio.run.coarse_bank-i;
}

static void bt_build_bank_table(void)
{
    // At divider 73, compare the centre and both endpoints of each 16-bank region.
    unsigned top=0;
    for (unsigned center=7;center<120;center+=16) {
        int mid=bt_vco_measure(center,73);
        if (mid<0) return;
        int low=bt_vco_measure(center-7,73);
        if (low<0) return;
        int high=bt_vco_measure(center+8,73);
        if (high<0) return;
        if (mid!=low || mid!=high) { top=center+8; break; }
    }
    if (!top) { trace.reject=5; radio.run.calibration=BT_CAL_FLAT; return; }
    radio.run.coarse_bank=top;
    radio.run.thresholds[47]=top;
    if (top<46) { trace.reject=6; radio.run.calibration=BT_CAL_INVALID; return; }
    unsigned last_low=73, previous_end=73, seen=0;
    for (unsigned i=0;i<47;i++) {
        unsigned end=last_low;
        for (;end<=171;++end) {
            int flags=bt_vco_measure(top-i,end);
            if (flags<0) return;
            seen|=1u<<flags;
            if (flags==2) break; // HIGH
            if (flags==1) last_low=end;
        }
        if (end>171) end=last_low=171;
        unsigned threshold=(last_low+previous_end-3)/2;
        if (i && threshold<radio.run.thresholds[i-1]) { trace.reject=7; radio.run.calibration=BT_CAL_INVALID; return; }
        radio.run.thresholds[i]=threshold;
        radio.run.rows=i+1;
        previous_end=end;
    }
    // A flat or saturated sweep gives no useful mapping around the operating divider.
    unsigned divider=121; // V23 RF setup passes 0x79 at 0x0205F244.
    if ((seen&6)!=6 || radio.run.thresholds[0]>=divider || radio.run.thresholds[46]<=divider) {
        trace.reject=(seen&6)!=6 ? 8 : radio.run.thresholds[0]>=divider ? 9 : 10;
        radio.run.calibration=BT_CAL_INVALID;
        return;
    }
    radio.run.divider=divider;
    radio.run.bank=bt_vco_bank(divider);
    radio.run.calibration=BT_CAL_VALID;
}

static void bt_calibrate(void)
{
    if (radio.run.calibration==BT_CAL_CLOCK) return;
    uint32_t fine=FM1_WL_VCO_FINE, band=FM1_WL_VCO_BAND;
    uint32_t mode=FM1_RF_REG(0x11940u);
    // V23 delay loops select a 4/8 MHz reference, 5 / 100 loop units.
    // Approximate four cycles/iteration with the independent 24 MHz timer.
    unsigned fast=FM1_RF_REG(0x40200u)&1;
    cal.edge=fast ? 3 : 5;
    cal.settle=fast ? 50 : 100;
    cal.start=fm1_ticks();
    FM1_RF_REG(0x11940u)=mode|(1u<<24);
    bt_build_bank_table();
    FM1_WL_VCO_FINE=fine;
    FM1_WL_VCO_BAND=band;
    FM1_RF_REG(0x11940u)=(FM1_RF_REG(0x11940u)&~(1u<<24))|(mode&(1u<<24));
    radio.run.elapsed_us=(fm1_ticks()-cal.start)/FM1_TICKS_PER_US;
}

static uint32_t bt_lut_word(unsigned entry,unsigned cmd,uint32_t word)
{
    if (radio.run.calibration!=BT_CAL_VALID || cmd!=0xdu || entry>=128) return word;
    ++radio.run.lut_words;
    return (word&~(127u<<9))|(bt_vco_bank((word>>21)&255u)<<9);
}

static int bt_cal_finish(void)
{
    if (radio.run.calibration==BT_CAL_NONE) return 1;
    // After group 8 and LUT programming, latch the selected operating pair.
    // On fallback this also releases the last exploratory probe from the latch.
    if (radio.run.calibration==BT_CAL_VALID) bt_vco_select(radio.run.bank,radio.run.divider);
    return bt_vco_latch();
}
