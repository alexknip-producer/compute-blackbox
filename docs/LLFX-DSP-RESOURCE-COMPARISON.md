# LLFX resource and DSP comparison

The baseline uses the distributed packages at `079acd4`. Both sides used the same M12 firmware, 48 kHz, 360 MHz and guitar DI. Measurements below come from simulation. The runtime, DMA policy and budgets were unchanged.

## Memory and processing at DMA8

Code pool is the complete resident image, shared between instances. Text is executable payload alone. State is the declared private allocation per instance before allocator alignment. CPU is average CPU0 audio IRQ time as a percentage of the available period; peak is the longest IRQ in microseconds. The DMA8 deadline is 166.67 µs. The last column is relative reduction in average IRQ cost.

| Effect | Code pool B | Text B | State B | CPU % | Peak µs | Min DMA | CPU change |
|---|---:|---:|---:|---:|---:|---:|---:|
| DDLY | 6122 → 8512 | 2582 → 4908 | 196448 → 83108 | 8.15 → 7.59 | 42.65 → 43.19 | 8 → 8 | +6.9% |
| PHASER | 4958 → 4902 | 2618 → 2562 | 300 | 7.22 → 7.14 | 43.05 → 49.29 | 8 → 8 | +1.0% |
| FLANGER | 7364 → 7390 | 2576 → 2602 | 8324 → 8316 | 8.32 → 8.03 | 46.76 → 46.23 | 8 → 8 | +3.6% |
| RING MOD | 8678 → 8590 | 3378 → 3290 | 152 → 140 | 8.06 → 8.02 | 50.05 → 49.98 | 8 → 8 | +0.4% |
| ROTORMASCHINE | 3702 | 2802 | 1280 → 1228 | 10.27 | 59.23 → 59.24 | 8 → 8 | 0.0% |
| ORGANOID | 2922 → 3026 | 2054 → 2158 | 8428 | 15.78 → 15.81 | 52.99 → 55.78 | 8 → 8 | -0.2% |
| TNMSCHN ALPHA | 4252 → 4180 | 2808 → 2736 | 1288 → 1280 | 29.33 → 27.44 | 68.89 → 80.33 | 8 → 8 | +6.4% |
| STEREOTOOL | 2882 | 782 | 56 | 5.24 | 33.35 | 8 → 8 | 0.0% |
| SC-02MASCHINE | 13794 | 6158 | 300 | 10.62 | 40.32 | 8 → 8 | 0.0% |
| COMPUTRESSOR | 2578 | 1022 | 68 | 6.74 | 31.68 | 8 → 8 | 0.0% |
| EPIANO | 6686 | 6490 | 7676 | 23.73 | 65.12 | 8 → 8 | 0.0% |

## DSP work

PI32 instruction counts isolate the module from the IRQ, scene timing and scheduler. At DMA8, average / maximum over 1,499 consecutive default blocks after the initial call were as follows. Identical control bytes, deterministic input and initial state gave identical output hashes for these seven default comparisons. The DDLY row covers startup; the filled-line measurements follow separately.

| Effect | Before | After | Change in mean | Implementation |
|---|---:|---:|---:|---|
| DDLY | 1115 / 1115 | 971.6 / 981 | -12.9% | Shared multi-rate history; stationary integer tap and disabled-path shortcuts. |
| PHASER | 765.5 / 795 | 761.5 / 790 | -0.5% | One-sided wrapping of positive phase increments. |
| FLANGER | 1105.5 / 1141 | 1019 / 1040 | -7.8% | One write cursor and valid history length for both channel rings. |
| RING MOD | 906.5 / 923 | 883.5 / 900 | -2.5% | Compact flags and reciprocal at the control tick. |
| ROTORMASCHINE | 2715.5 / 2890 | 2715.5 / 2890 | 0.0% | Reserve the measured structure size; latch and DSP text unchanged. |
| ORGANOID | 4944.6 / 11350 | 4671 / 10903 | -5.5% | Contiguous correlation windows avoid per-sample masks, with wrap fallback. |
| TNMSCHN ALPHA | 8922.9 / 9052 | 8792.9 / 8922 | -1.5% | Hoist band-invariant loads; remove unused state and localize the previous wet sample. |

STEREOTOOL already has an identity fast path. COMPUTRESSOR already caches gain and envelope coefficients. SC-02MASCHINE and EPIANO were included in the recent-module baseline and retained their published binaries. Their unchanged costs are included above.

## DDLY filled-line measurements

83,108 bytes (81.16 KiB) per instance, down by 113,340 bytes (110.68 KiB, 57.7%). The 48 kHz read/write path uses a shared PCM16 ring. Long repeats use filtered 24 kHz pages and linear reconstruction. Two mixed-rate taps during TIME glides cost more than two taps in uniform history. No history is copied in the IRQ. See [DDLY](../modules/pedal-effects/DDLY.md) for rate selection and spillover.

The PI32 probe fills 65,024 frames first, then counts 8,192 stationary frames or 65,024 transition frames. Values are mean / maximum instructions per block, excluding graph and IRQ overhead. Reproduce the new column with `python3 tests/ddly.py build/modules/pedal-effects/ddly.llfx --profile`.

| Case | DMA8 before | DMA8 after | DMA16 before | DMA16 after |
|---|---:|---:|---:|---:|
| 400 ms, fixed | 1251 / 1251 | 992.8 / 1020 | 2427 / 2427 | 1854.4 / 1896 |
| 1000 ms, fixed | 1251 / 1251 | 1235.8 / 1263 | 2427 / 2427 | 2341.4 / 2383 |
| 400 ms, both feedback filters | 1323 / 1323 | 1080.8 / 1108 | 2571 / 2571 | 2030.4 / 2072 |
| 400 ms, full MOD | 1392.8 / 1417 | 1399.6 / 1475 | 2710.5 / 2713 | 2684.3 / 2767 |
| 400 ms, full SPREAD | 1419 / 1419 | 1558.7 / 1614 | 2763 / 2763 | 3006.4 / 3090 |
| 1000 ms, filters, full MOD/SPREAD, 110% feedback | 1712.3 / 1737 | 1969.6 / 2044 | 3349.5 / 3353 | 3830.1 / 3912 |
| 799 → 1200 ms, full MOD/SPREAD, 110% feedback | 1742.2 / 1890 | 2714.1 / 3045 | 3409.3 / 3546 | 5333.6 / 5793 |
| 1200 → 799 ms, same settings | 1760.1 / 1906 | 2406.3 / 3142 | 3445.3 / 3578 | 4705.9 / 6010 |

Long repeats attenuated a 13.5, 16, 18, 21 and 23 kHz input to below 0.5% RMS in the host regression. At 800 ms the 18 kHz repeat retained over 99% RMS; at 801 ms the 1 kHz repeat retained over 98%. A 50 Hz tone crossed the boundary under TIME and BPM changes without a single-sample step exceeding 0.012 FS. Old v1 and v2 LLP snapshots with 2000 ms and active modulation gave byte-identical strict output to the equivalent new 1200 ms preset.

## COMPUMULATOR strict matrix

Each cell gives CPU0 IRQ mean (%) / peak (µs), before → after. Each 12,288-frame scenario includes scene bypass and reactivation. Admission was checked against the enabled mask and actual module CRCs. A missing baseline cell denotes a graph that could not allocate its private state. All admitted runs finished with zero late or overwritten blocks and no DMA faults. MINIMAL settled at 8.

| Graph | FIXED 8 | FIXED 16 | FIXED 32 | FIXED 64 | FIXED 128 | MINIMAL |
|---|---|---|---|---|---|---|
| DDLY | 8.1/42.7 → 7.6/43.2 | 6.4/65.8 → 5.9/65.0 | 5.9/87.0 → 5.4/83.7 | 5.5/129.5 → 5.1/122.9 | 5.3/214.5 → 4.8/201.4 | 8.2/41.4 → 7.6/43.2 |
| PHASER | 7.2/43.1 → 7.1/49.3 | 5.2/45.1 → 5.1/53.3 | 4.7/73.2 → 4.7/66.7 | 4.4/108.6 → 4.4/107.3 | 4.1/178.5 → 4.1/178.4 | 7.2/42.2 → 7.2/49.3 |
| FLANGER | 8.3/46.8 → 8.0/46.2 | 6.3/67.7 → 6.1/75.7 | 5.8/82.6 → 5.5/83.6 | 5.5/122.4 → 5.2/119.5 | 5.2/198.3 → 4.9/192.5 | 8.3/45.3 → 8.0/44.9 |
| RING MOD | 8.1/50.1 → 8.0/50.0 | 6.1/67.1 → 6.1/60.7 | 5.7/85.0 → 5.6/83.5 | 5.3/120.9 → 5.3/120.4 | 5.0/192.8 → 5.0/191.8 | 8.1/50.0 → 8.0/50.0 |
| ROTORMASCHINE | 10.3/59.2 | 8.5/75.1 | 8.0/100.2 | 7.6/163.7 | 7.4/256.7 → 7.4/256.6 | 10.3/53.0 |
| ORGANOID | 15.8/53.0 → 15.8/55.8 | 14.3/89.3 → 14.0/86.8 | 13.8/154.4 → 13.5/159.7 | 13.4/278.2 → 13.1/267.4 | 13.2/437.0 → 12.8/431.8 | 16.0/51.7 → 15.8/59.5 |
| TNMSCHN ALPHA | 29.3/68.9 → 27.4/80.3 | 27.6/128.3 → 26.0/125.0 | 27.1/224.0 → 25.5/215.2 | 26.7/415.8 → 25.2/396.0 | 26.3/794.5 → 24.8/752.7 | 29.3/68.9 → 27.7/74.1 |
| STEREOTOOL | 5.2/33.4 | 3.5/55.8 | 3.0/70.6 | 2.6/80.0 | 2.4/116.4 | 5.2/34.0 |
| SC-02MASCHINE | 10.6/40.3 | 8.6/74.1 | 8.2/100.0 | 7.8/153.8 | 7.5/258.5 | 10.6/38.9 |
| COMPUTRESSOR | 6.7/31.7 | 4.9/41.9 | 4.5/72.7 | 4.1/101.4 | 3.8/169.8 | 6.7/32.8 |
| EPIANO | 23.7/65.1 | 21.9/100.4 | 21.4/172.5 | 21.1/322.6 | 20.8/623.3 | 23.7/67.6 |
| ddly + ddly | — → 10.7/47.5 | — → 8.5/67.5 | — → 8.1/105.8 | — → 7.7/169.7 | — → 7.4/295.0 | — → 10.7/42.0 |
| ddly + STRECKWERK + nebelmaschine | — → 19.1/53.4 | — → 15.7/80.2 | — → 15.3/143.9 | — → 14.9/258.1 | — → 14.7/487.8 | — → 19.1/53.4 |
| phaser + flanger + ring-mod + rotormaschine | 20.0/70.8 → 19.7/67.3 | 16.3/92.0 → 16.0/106.1 | 15.9/159.4 → 15.6/157.6 | 15.5/274.9 → 15.2/271.4 | 15.2/480.7 → 14.9/473.7 | 20.0/66.0 → 19.7/67.3 |

Two DDLY instances share their code image. Four removals and re-additions of the second instance on MINIMAL returned both state pointers and the image address to their initial values. Both slots remained active. An additional 170,496-frame high-feedback test swept TIME over MIDI with maximum MOD and SPREAD and both feedback filters active. Its peak was 48.48 µs at DMA8 and 74.43 µs at DMA16. Both renders met every deadline. A separate two-instance ASan/UBSan host run exercised mixed DMA sizes, buffer wrap and the 32-bit sample-clock wrap.

A separate host comparison exercised all five RING MOD carrier waves with maximum modulation, stereo spread and envelope depth. Replacing the reciprocal approximation changed the output by at most 14 PCM24 counts (below 0.74 count RMS for every wave).

ORGANOID and TNMSCHN remain the most expensive changed modules. Their full-IRQ peaks occurred in the MIDI scene-change windows. The firmware’s per-slot DMA8 peak counter fell from 1157 to 1076 for ORGANOID and from 1066 to 1000 for TNMSCHN in these runs. These finite scenarios establish headroom for the tested graphs; the figures do not qualify arbitrary chains or physical hardware.
