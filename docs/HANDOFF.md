# COMPUTE Task 03 handoff

## Current development handoff

Continue experimental M3 development on `m3-development-48k`. Use `make m3-dev` for the 48 kHz/DMA16 development package. Start with the standalone Smart Gate, then the tuner and USB Audio/ASRC. The operator already listened to RAW THRU at 48 kHz on DMA64, DMA32 and DMA16. The stress capture and RME calibration are deferred. M2 physical qualification and M4 entry remain open.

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

After the 0.2.2 dma-start fix (source `a4851f8907aa714c4af8e1bd691274de68ec8811`), the operator reports sound, adjustable volume and 44100 on the display. The photo confirms the build label, RAW THRU, Master 50% (+0.0 dB), DMA64 44100 and Faults 0 at the time of capture. The operator reports five clean starts with zero displayed faults. The operator deferred physical rollback. The operator reported normal operation on bench-perf-48000-64. The photo shows RAW THRU, DMA64 48000, Faults 0 and Master 58% (+1.9 dB). The operator also reports normal operation on DMA32 without a counter reading. The operator heard clean audio on DMA16 with no clicks or dropouts. Duration and counters were not recorded. One mono export per size gives source-relative peak offsets of 55/87/151 frames. The operator deferred RME correction. The deferred bench procedure covers a 30-minute DMA16 continuity check with idle and busy USB-MIDI and foreground LCD updates. Physical rollback, recovery and calibrated timing remain **NOT RUN · OPEN**. [Bench procedure](BENCH.md#next-check-on-the-reported-pedal) · [Build hashes and host checks](evidence/dma-start-host.txt)

## Next pedal display iteration

At 51% on the Black Box, the large Master digits and percent sign showed visible stair-stepping. The renderer doubles each pixel of the 18 px Liberation Sans Bold glyphs. Rasterize digits 0–9 and the percent sign from the font outlines at the final display size with antialiasing, and draw them at 1:1. Reserve a visibly pixelated treatment for typefaces designed on a pixel grid. Check 51% on the physical LCD and verify that 100% fits.

Store only those 11 large glyphs in flash. Generate them offline, trim empty margins and reuse the existing 2-bit coverage format and LCD pixel buffers. Report the linked application and static RAM size deltas against 0.2.2 (28,564 bytes of application payload and 10,736 bytes of main RAM through BSS).

## Original qualification sequence

1. Capture the working 44.1 kHz baseline and complete the physical M2 exit record on the identified board. Publish the passing workload rows, digital timing, worst-case margin, calibrated LL 964 comparison and verified physical rollback.
2. Execute the M3 prompt below on a qualified row. Archive Gate, tuner, USB Audio/ASRC and analog isolation results under simultaneous MIDI/LCD activity.
3. M4 remains pending. Once M3 passes, its handoff must identify the exact build and qualified workloads for the multi-input graph, parallel branches, independent Raw DI analyzer and two module instances. [Milestone criteria](ROADMAP.md#milestone-exit-criteria)

## Deferred qualification session

Use **GPT-6.2 Astra with Extra High reasoning** for the M2 physical bench. Bring a supported app-at-0x4000 board, recoverable LL 964, the tagged COMPUTE pair, a simultaneous reference/return interface, an analyzer and the matching debugger/ELF. Validate the tagged baseline first. Then run the default M2 image and paired perf/trace matrix. Return an immutable link and hashes for board/setup photos, control and install transcripts, clock traces, decoded stereo, CPU0 worst response, minimum ownership window, counters, cold/switch/stress results and calibrated WAV/CSV. USB Audio and BLE IRQ coexistence require new measurements when those services exist. The board's CPU1 remains held during M2.

No M3 code was introduced. Begin M3 on the hardware-qualified RAW THRU configuration once the M2 exit decision and rollback evidence are recorded. A failed baseline boot, signal or recovery test should be isolated against Task 01 before adding services. Retain Astra / Extra High for the first M3 integration because the real USB interrupt budget and converter-clock tolerance are still unknown.

## Prompt for the outstanding M2 bench

```text
Run the physical M2 qualification in docs/BENCH.md on the identified, recoverable Black Box. Use GPT-6.2 Astra with Extra High reasoning. Start from the Task 03 handoff and verify the exact board layout, tagged baseline and rollback first. Archive the physical setup, build and ELF digests, raw traces, WAV/CSV and workload results. Record a decision for each rate/size/workload, including the worst measured margin, observed digital timing and calibrated LL 964 comparison. Mark unrun tests NOT RUN and unresolved criteria open. Keep M3 pending until M2 physical exit is documented.
```

## M3 prompt after physical M2 exit

```text
Execute COMPUTE Task 03, M3 — Core Services only. Use GPT-6.2 Astra with Extra High reasoning. Work in alexknip-producer/compute-blackbox. Read README.md, NOTICE.md, docs/COMPUTE-SPEC.md, docs/ROADMAP.md, docs/DEVELOPMENT-STATE.md, docs/BENCH.md and docs/HANDOFF.md. Record the current main SHA and the M2 source, evidence and handoff revision. Preserve unrelated changes. Use Pitschmaschine only as a pinned read-only reference.

First verify the M2 exit decision, board revision, rollback package, physical baseline, passing rate/size/workload rows, worst-case margin and calibrated LL 964 comparison. Reproduce make check and the selected package/manifest. If M2 physical exit is still open, report the missing bench records and keep M3 pending. Do not promote an experimental rate or DMA size.

On qualified hardware implement the spec's standalone adaptive Smart Gate with independent AUTO Attack/Release and no lookahead, the built-in tuner, and USB Audio with independently measured USB clock tracking/ASRC. Keep USB resampling outside the normal analog route and preserve exact unity RAW THRU, signed PCM clamp, smooth Master, race-free CLIP, startup mute, flash/update/rollback and allocation-free audio callbacks. Use compatible rate/block constraints at activation. Test USB 44.1/48 host streams, connect/disconnect, drift, underruns and simultaneous MIDI/LCD activity against M2 worst-case criteria. Report CPU0/CPU1 roles and RAM, observed digital timing and calibrated analog onset separately. Keep BLE coexistence open for M9. Leave graph scheduling, LLFX, presets, NAM and effects to their milestones.

Archive build IDs, digests, commands, physical setup and raw measurements. Commit tested work, update the four state documents and supply an M4 handoff only when warranted by the results. Mark each unrun physical test NOT RUN and each unmet exit criterion open.
```
