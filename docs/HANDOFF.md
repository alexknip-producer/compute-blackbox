# COMPUTE — development handoff

For current builds, checks and engineering workflows, start with the [engineering index](ENGINEERING.md).

## M8 handoff · 2026-12-01

The active source branch is `main`. Firmware reports 0.2.2 and the installer default is `m8-nam-diag-01` (source baseline `c0529a9017b91902413e12114f1820344a229192`). Current development includes native 48 kHz routing, the LLFX library and SDK, 40 presets with four scenes, editor/Copilot, micro presets, storage backup/restore and the newest creative modules. The published default is a diagnostic build, not a release candidate.

The immediate unresolved failure is physical NAM activation: captures can report NAM needs CPU1 even on a freshly started pedal with an empty preset. Emulator results do not close this hardware issue. Preserve resource-admission checks and gather BOOT, AFTER and SRAM diagnostic records; for runtime failures collect RUN FAULT, EXCEPTION, RETIRE and FAULT TIMING. See the [NAM procedure](../modules/nam/README.md#cpu1-diagnostic-build).

Use [ROADMAP.md](ROADMAP.md) for the current priorities and remaining physical validation, [LLP.md](LLP.md) for player controls, and the [installer catalog](../web/catalog.js) for available package IDs. The historical records below remain valid for their stated revisions only.

## Historical M3–M6 development handoff

M3 software integration is available on `m3-development-48k`. Formal M2 and M3 physical exit are **OPEN**. The owner authorized experimental development at 48 kHz/DMA16. Five clean starts with Faults 0 apply to the 44.1 kHz/DMA64 public baseline. Listening on 48 kHz DMA64/32/16 and the existing source-relative WAV results are recorded in DEVELOPMENT-STATE.

| Build | Source commit | Intended use |
|---|---|---|
| `bench-perf-48000-16` | `960aa815530e3b3db7422a16864e57c0497053fc` | Reproduced Task 03 intake pair |
| `m3-gate-01` | `e4eb5dc0ed04822eb9df84a78548ca1b5ae3de07` | First physical gate comparison, **NOT RUN** |
| `m3-tuner-01` | `6ec90df0a8741b8e4c051ccd16ff8ac0fb76c43e` | Intermediate host-tested tuner |
| `m3-core-01` and `m3-core-trace-01` | `a19f595591982e6421a3e336a6bfb50d9a8d28b7` | First integrated gate, tuner and duplex USB Audio |
| `m3-core-02` and `m3-core-trace-02` | `b54329dd86cafccec8b96cad517e8dbd8fa41a98` | PARA navigation, manual or adaptive Threshold, silent tuner |
| `m3-core-03` and `m3-core-trace-03` | `798ab74e9ab8ae29cdde18c8a09797594e005eb1` | Separate PCM and MIDI USB functions |
| `m3-core-04` and `m3-core-trace-04` | `0daf90938bfa9dcea3073ffa7bb3b3caee1b99d6` | Factory V21 USB name and IDs. Build with `make m3-dev m3-trace` |
| `m4-chain-01` | `5976ba5b2cebfea47dda4ac8d04a4ab00cf9402c` | Serial guitar chain, booting empty. Build with `make m4-dev` at this revision. |
| `m4-route-02` | `042867e1ff8c4b0514173e73f6032169417fa219` | Serial and parallel routes sized for active instances. Build with `make m4-dev`. |
| `m5-klon-01` | `eb40e0bc9ff94b71cd396c064e845ae061194f1c` | RAM LLFX, Klon Drive, instance controls and CPU usage. Build with `make m5-dev klon-drive`. |

The M6 storage handoff used `m6-store-02` and its matching local KENTAUR build. Install it, power-cycle and check audio, PARA and DOWN bypass. Reconnect, remove it and power-cycle again for RAW THRU. The current KENTAUR is in the editor library for compatible firmware. [M6 evidence](DEVELOPMENT-STATE.md#m6-persistent-effects) · [Editor library](https://alexknip-producer.github.io/compute-blackbox/editor.html#library)

The owner confirmed gate/bypass, tuner A2 and zero displayed faults in the earlier trials. On the reported m3-core-03 install Windows listed both a recording and a playback device, first as Hortator and then as COMPUTE BlackBox. Discovery on that setup passed. Physical audio transfer remains NOT RUN.

The M3 installer default was m3-core-04. The application uses the stock V21 BlackBox USB identity for Windows and keeps the BlackBox_970 updater handshake. The unmodified reference updater identified it on a simulated USB-Midi port. Factory Windows flasher detection and physical 48 kHz streaming remain NOT RUN. [M3 installer link](https://alexknip-producer.github.io/compute-blackbox/?version=m3-core-04) · [Identity and build evidence](evidence/m3-core-04-usb.txt) · [Operator report](BENCH.md#windows-audio-discovery)

The earlier m3-gate-01 / m3-core-01 ZIP includes the matched binaries, ELF, map, section sizes, manifests and RAM update loader for gate, integrated performance and integrated trace. Verify with `sha256sum -c SHA256SUMS` after extraction. Archive scope, raw host clock windows and board evidence are described in the state record. The first analog M4 route can proceed while M3 USB verification is deferred. The owner has deferred hands-on checks to a combined session. Continue the analog graph with host verification between builds. The formal handoff follows confirmed M3 exit. [Next development step](ROADMAP.md#current-work) BLE coexistence belongs to M9. [Matched artifacts](evidence/m3-targets.zip) · [File digests](evidence/m3-targets.sha256) · [M3 results](DEVELOPMENT-STATE.md#task-03-core-services)

## Historical Task 03 intake

**M3 pending at intake. M2 physical exit open.** Task 03 reproduced the normal M2 firmware, the tagged Task 01 rollback pair and the pinned LL 964 rollback simulation. Zero rate/size/workload rows passed physical qualification. M3 implementation awaits the board-specific bench record. [Task 03 results and missing records](DEVELOPMENT-STATE.md#task-03-entry-decision)

| Revision | Exact identifier |
|---|---|
| Main at intake and peeled Task 01 tag | `a87e38d278f9192384dd9b9c32527f06e1fc03e5` |
| M2 firmware and software tests on `task02-m2` | `fec7b4020e1405784518de57f342a3837b52ae4d` |
| M2 evidence, artifact inventory and Task 02 handoff on `task02-m2` | `1e4f26feb3e87c448e7dd413bec302755b577711` |
| Pitschmaschine read-only reference | `fc2443d3aec6a6c734499fff5af0f26485000a82` |
| Tagged COMPUTE 0.1.0 rollback/reference FWSC | `b422740cc092ecd6314977663f52ac5b3a2b2eeb872eb8337643f465d68ef2b1` |
| Normal COMPUTE 0.2.0 FWSC | `3faa79ced7054743172af866e73285fcbea1439b21fed60b8f71d56272f0cd66` |
| Pinned v54.3 LL BlackBox_964 FWSC | `48ba23679abeb5127e5f56aa035c173a75e54d5ffb749a0582ef5c6434d9f7bc` |

Task 03 records are on `task03-m3`, based on the M2 handoff. The selected build is `COMPUTE 0.2.0 baseline` (`BlackBox_970`), with manifest SHA-256 `c1482e44391886fac572d18718392d404690af31b214f76b925d5bb7b47e3c9a`. Use the matching local ELF and record its digest when capturing hardware timing. [Host verification](evidence/task03-host.txt) · [M2 artifact inventory](M2-ARTIFACTS.csv)

The operator reproduced silence on 0.2.1 at Master 51% (+0.2 dB). Its screen reported TX DMA address, Faults 0 and 00000000/01C08028. The baseline startup guard tried to read a write-only register before enabling the channels. The same unsupported read was present in the callback. [Physical report and SDK finding](DEVELOPMENT-STATE.md#022-dma-start)

After the 0.2.2 dma-start fix (source `a4851f8907aa714c4af8e1bd691274de68ec8811`), the operator reports sound, adjustable volume and 44100 on the display. The photo confirms the build label, RAW THRU, Master 50% (+0.0 dB), DMA64 44100 and Faults 0 at the time of capture. The operator reports five clean starts with zero displayed faults. The operator deferred physical rollback. The operator reported normal operation on bench-perf-48000-64. The photo shows RAW THRU, DMA64 48000, Faults 0 and Master 58% (+1.9 dB). The operator also reports normal operation on DMA32 without a counter reading. The operator heard clean audio on DMA16 with no clicks or dropouts. Duration and counters were not recorded. One mono export per size gives source-relative peak offsets of 55/87/151 frames. The operator deferred RME correction. The deferred bench procedure covers a 30-minute DMA16 continuity check with idle and busy USB-MIDI and foreground LCD updates. Physical rollback, recovery and calibrated timing remain **NOT RUN · OPEN**. [Bench procedure](BENCH.md#reported-pedal-results-and-deferred-continuity-test) · [Build hashes and host checks](evidence/dma-start-host.txt)

## Deferred pedal display improvement

At 51% on the Black Box, the large Master digits and percent sign showed visible stair-stepping. The renderer doubles each pixel of the 18 px Liberation Sans Bold glyphs. Rasterize digits 0–9 and the percent sign from the font outlines at the final display size with antialiasing, and draw them at 1:1. Reserve a visibly pixelated treatment for typefaces designed on a pixel grid. Check 51% on the physical LCD and verify that 100% fits.

Store only those 11 large glyphs in flash. Generate them offline, trim empty margins and reuse the existing 2-bit coverage format and LCD pixel buffers. Report the linked application and static RAM size deltas against 0.2.2 (28,564 bytes of application payload and 10,736 bytes of main RAM through BSS).

## Deferred physical qualification

The owner's bench covers the assembled pedal, its controls and USB, and external RME measurements. Board probing and debugger traces are outside that scope. Internal digital timing and ownership margin remain OPEN. Rollback work is deferred until a release exists. The original intake and its superseded sequencing are preserved in the starting revision. [M2 bench](BENCH.md#m2-acceptance-and-rejection) · [Historical handoff](https://github.com/alexknip-producer/compute-blackbox/blob/960aa815530e3b3db7422a16864e57c0497053fc/docs/HANDOFF.md)
