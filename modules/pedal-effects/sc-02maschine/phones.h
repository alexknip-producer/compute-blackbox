// SPDX-License-Identifier: GPL-3.0-only
// SC-02/SSI-263A steady-state vowel formant centres, rounded to 25 Hz.
// Acoustic approximation using the STIMMVERK SV02 frequency law; no ROM bytes,
// command timing, DAC codes, or amplitude tables are embedded.
// Relocatable LLFX: keep packed frequency words as immediates.
INLINE unsigned locus(unsigned phone)
{
    volatile unsigned index=phone;
    if (index==0) return 0x906e580eu; // E: 350, 2200, 2750, 3600 Hz
    if (index==1) return 0x8c6b5813u; // E1: 475, 2200, 2675, 3500 Hz
    if (index==2) return 0x906e550cu; // Y: 300, 2125, 2750, 3600 Hz
    if (index==3) return 0x8564520eu; // YI: 350, 2050, 2500, 3325 Hz
    if (index==4) return 0x906e5810u; // AY: 400, 2200, 2750, 3600 Hz
    if (index==5) return 0x93725b0cu; // IE: 300, 2275, 2850, 3675 Hz
    if (index==6) return 0x89684c13u; // I: 475, 1900, 2600, 3425 Hz
    if (index==7) return 0x85644f14u; // A: 500, 1975, 2500, 3325 Hz
    if (index==8) return 0x81614814u; // AI: 500, 1800, 2425, 3225 Hz
    if (index==9) return 0x85644518u; // EH: 600, 1725, 2500, 3325 Hz
    if (index==10) return 0x85644819u; // EH1: 625, 1800, 2500, 3325 Hz
    if (index==11) return 0x8564481cu; // AE: 700, 1800, 2500, 3325 Hz
    if (index==12) return 0x8564411eu; // AE1: 750, 1625, 2500, 3325 Hz
    if (index==13) return 0x8564301eu; // AH: 750, 1200, 2500, 3325 Hz
    if (index==14) return 0x8564351eu; // AH1: 750, 1325, 2500, 3325 Hz
    if (index==15) return 0x81612a1cu; // AW: 700, 1050, 2425, 3225 Hz
    if (index==16) return 0x85642416u; // O: 550, 900, 2500, 3325 Hz
    if (index==17) return 0x85642413u; // OU: 475, 900, 2500, 3325 Hz
    if (index==18) return 0x81612a17u; // OO: 575, 1050, 2425, 3225 Hz
    if (index==19) return 0x81613d10u; // IU: 400, 1525, 2425, 3225 Hz
    if (index==20) return 0x81613511u; // IU1: 425, 1325, 2425, 3225 Hz
    if (index==21) return 0x79592410u; // U: 400, 900, 2225, 3025 Hz
    if (index==22) return 0x75551d0cu; // U1: 300, 725, 2125, 2925 Hz
    if (index==23) return 0x85643517u; // UH: 575, 1325, 2500, 3325 Hz
    if (index==24) return 0x85643019u; // UH1: 625, 1200, 2500, 3325 Hz
    if (index==25) return 0x8564301bu; // UH2: 675, 1200, 2500, 3325 Hz
    if (index==26) return 0x8564391bu; // UH3: 675, 1425, 2500, 3325 Hz
    if (index==27) return 0x63443514u; // ER: 500, 1325, 1700, 2475 Hz
    if (index==28) return 0x81614816u; // :A: 550, 1800, 2425, 3225 Hz
    if (index==29) return 0x7d5d450eu; // :OH: 350, 1725, 2325, 3125 Hz
    if (index==30) return 0x7d5d410cu; // :U: 300, 1625, 2325, 3125 Hz
    if (index==31) return 0x81614809u; // :UH: 225, 1800, 2425, 3225 Hz
    if (index==32) return 0x81614114u; // E2: 500, 1625, 2425, 3225 Hz
    return 0x8564301eu;
}
