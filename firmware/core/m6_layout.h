// SPDX-License-Identifier: GPL-3.0-only
// Physical NOR offsets on the COMPUTE 1 MiB / app-at-0x4000 layout.
#define M6_STORE_LO 0x40000u
#define M6_STORE_HI 0x90000u
#define M6_SECTOR   0x1000u
// Five pairs of M7 snapshot sectors. Both M6 updater stages stop below M6_STORE_LO.
#define LLP_LO M6_STORE_HI
#define LLP_HI (LLP_LO + 10*M6_SECTOR)

#define PANEL_PREFS_LO LLP_HI
#define PANEL_PREFS_HI (PANEL_PREFS_LO + M6_SECTOR)
#define LLP_EXT_LO PANEL_PREFS_HI
#define LLP_EXT_HI (LLP_EXT_LO + 6*M6_SECTOR)
#define LLP_WORK_LO LLP_EXT_HI
#define LLP_WORK_HI (LLP_WORK_LO + 2*M6_SECTOR)
