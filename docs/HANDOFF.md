# COMPUTE Task 02 handoff

**M2 is incomplete.** The normal firmware starts the existing 44.1 kHz/DMA64 RAW THRU target. Automatic selection has zero physically qualified modes. All six combinations are available in bench builds. Their target packages, host pairing and restart tests, sanitizers and simulated rollback passed. Physical timing, sound and recovery are **NOT RUN**.

| Revision | Exact identifier |
|---|---|
| Main at intake and peeled Task 01 tag | `a87e38d278f9192384dd9b9c32527f06e1fc03e5` |
| M2 firmware and software tests on `task02-m2` | `fec7b4020e1405784518de57f342a3837b52ae4d` |
| Pitschmaschine read-only reference | `fc2443d3aec6a6c734499fff5af0f26485000a82` |
| Tagged COMPUTE 0.1.0 rollback/reference FWSC | `b422740cc092ecd6314977663f52ac5b3a2b2eeb872eb8337643f465d68ef2b1` |
| Normal COMPUTE 0.2.0 FWSC | `3faa79ced7054743172af866e73285fcbea1439b21fed60b8f71d56272f0cd66` |
| Pinned v54.3 LL BlackBox_964 FWSC | `48ba23679abeb5127e5f56aa035c173a75e54d5ffb749a0582ef5c6434d9f7bc` |

Use the branch containing this handoff and record its tip with `git rev-parse HEAD`. The firmware commit above excludes the subsequent documentation-only changes. The original Task 01 handoff remains available at `git show task01-m0-m1:docs/HANDOFF.md`. Software results and memory are in [DEVELOPMENT-STATE.md](DEVELOPMENT-STATE.md). Board procedures and admission thresholds are in [BENCH.md](BENCH.md). The build ledger includes the manifest and full digests for each of the 12 controlled experiments plus the normal image. [Artifact inventory](M2-ARTIFACTS.csv)

## Next session

Use **GPT-6.2 Astra with Extra High reasoning** for the M2 physical bench. Bring a supported app-at-0x4000 board, recoverable LL 964, the tagged COMPUTE pair, a simultaneous reference/return interface, an analyzer and the matching debugger/ELF. Validate the tagged baseline first. Then run the default M2 image and paired perf/trace matrix. Return an immutable link and hashes for board/setup photos, control and install transcripts, clock traces, decoded stereo, CPU0 worst response, minimum ownership window, counters, cold/switch/stress results and calibrated WAV/CSV. USB Audio and BLE IRQ coexistence require new measurements when those services exist. The board's CPU1 remains held during M2.

No M3 code was introduced. Begin M3 on the hardware-qualified RAW THRU configuration once the M2 exit decision and rollback evidence are recorded. A failed baseline boot, signal or recovery test should be isolated against Task 01 before adding services. Retain Astra / Extra High for the first M3 integration because the real USB interrupt budget and converter-clock tolerance are still unknown.

## Ready-to-run M3 prompt

```text
Execute COMPUTE Task 03, M3 — Core Services only. Use GPT-6.2 Astra with Extra High reasoning. Work in alexknip-producer/compute-blackbox. Read README.md, NOTICE.md, docs/COMPUTE-SPEC.md, docs/ROADMAP.md, docs/DEVELOPMENT-STATE.md, docs/BENCH.md and docs/HANDOFF.md. Record the current main SHA and the M2 source, evidence and handoff revision. Preserve unrelated changes. Use Pitschmaschine only as a pinned read-only reference.

First verify the M2 exit decision, board revision, rollback package, physical baseline, passing rate/size/workload rows, worst-case margin and calibrated LL 964 comparison. Reproduce make check and the selected package/manifest. If M2 physical exit is still open, report the missing bench records and keep M3 pending. Do not promote an experimental rate or DMA size.

On qualified hardware implement the spec's standalone adaptive Smart Gate with independent AUTO Attack/Release and no lookahead, the built-in tuner, and USB Audio with independently measured USB clock tracking/ASRC. Keep USB resampling outside the normal analog route and preserve exact unity RAW THRU, signed PCM clamp, smooth Master, race-free CLIP, startup mute, flash/update/rollback and allocation-free audio callbacks. Use compatible rate/block constraints at activation. Test USB 44.1/48 host streams, connect/disconnect, drift, underruns and simultaneous MIDI/LCD activity against M2 worst-case criteria. Report CPU0/CPU1 roles and RAM, observed digital timing and calibrated analog onset separately. Keep BLE coexistence open for M9. Leave graph scheduling, LLFX, presets, NAM and effects to their milestones.

Archive build IDs, digests, commands, physical setup and raw measurements. Commit tested work, update the four state documents and supply an M4 handoff only when warranted by the results. Mark each unrun physical test NOT RUN and each unmet exit criterion open.
```
