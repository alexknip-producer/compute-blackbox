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
    return 0;
}
