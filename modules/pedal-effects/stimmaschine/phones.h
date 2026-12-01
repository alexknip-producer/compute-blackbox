// SPDX-License-Identifier: GPL-3.0-only
// Acoustic targets from STIMMVERK Articulation.h / Votrax.h, projected
// onto the VS-6 grid. The K locus and voiced Z offsets are model-specific.
// Original acoustic calibration (C) 2026 Leo Kuroshita, Hügelton Instruments.
INLINE unsigned locus(unsigned phone)
{
    // LLFX code is relocatable; keep target words as immediates.
    volatile unsigned index=phone;
    if (index==0) return 13 | (6 << 5) | (9 << 10); // A
    if (index==1) return 6 | (11 << 5) | (10 << 10); // E
    if (index==2) return 2 | (14 << 5) | (13 << 10); // I
    if (index==3) return 7 | (3 << 5) | (9 << 10); // O
    if (index==4) return 3 | (1 << 5) | (7 << 10); // U
    if (index==5) return 5 | (12 << 5) | (10 << 10); // IH
    if (index==6) return 9 | (10 << 5) | (10 << 10); // EH
    if (index==7) return 10 | (10 << 5) | (9 << 10); // AE
    if (index==8) return 12 | (4 << 5) | (9 << 10); // AA
    if (index==9) return 9 | (2 << 5) | (9 << 10); // AO
    if (index==10) return 5 | (4 << 5) | (7 << 10); // UH
    if (index==11) return 10 | (5 << 5) | (9 << 10); // AH
    if (index==12) return 6 | (6 << 5) | (2 << 10); // ER
    if (index==13) return 6 | (7 << 5) | (8 << 10); // AX
    if (index==14) return 1 | (14 << 5) | (13 << 10); // Y
    if (index==15) return 2 | (0 << 5) | (7 << 10); // W
    if (index==16) return 3 | (4 << 5) | (10 << 10); // L
    if (index==17) return 4 | (4 << 5) | (1 << 10); // RA
    if (index==18) return 1 | (4 << 5) | (6 << 10); // M
    if (index==19) return 1 | (9 << 5) | (10 << 10); // N
    if (index==20) return 1 | (13 << 5) | (12 << 10); // NY
    if (index==21) return 1 | (14 << 5) | (10 << 10); // NG
    if (index==22) return 2 | (7 << 5) | (9 << 10); // NM
    if (index==23) return 1 | (2 << 5) | (6 << 10); // P
    if (index==24) return 1 | (10 << 5) | (10 << 10); // T
    if (index==25) return 1 | (11 << 5) | (3 << 10); // K
    if (index==26) return 2 | (3 << 5) | (7 << 10); // F
    if (index==27) return 2 | (9 << 5) | (10 << 10); // S
    if (index==28) return 2 | (11 << 5) | (9 << 10); // SH
    if (index==29) return 2 | (6 << 5) | (8 << 10); // X
    if (index==30) return 2 | (7 << 5) | (10 << 10); // TH
    if (index==31) return 3 | (13 << 5) | (15 << 10); // Z
    return 0;
}
