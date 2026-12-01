# Pedal observations and bench qualification

**Historical physical test record.** This document preserves observations and procedures for specific firmware builds, including the early M2/M3 trials. The current platform is M8 (0.2.2); see [current status](ROADMAP.md) and [current handoff](HANDOFF.md) before choosing a build or running a procedure. Earlier failures and passes describe the tested revisions only, not the current default firmware. Physical qualification gates remain open where no corresponding evidence exists.

The M3 bench covers Windows USB identity and audio streaming. The M2 procedures below are available for qualification of a supported configuration. The operator works on the assembled pedal.

**M2 physical exit OPEN.** The operator reports that the Master percentage changes on 0.2.0 baseline while audio stays stopped at every tested setting. The analog smoke test also failed on 0.2.1. The operator photo shows TX DMA address and 00000000/01C08028. No rate/size/workload row has passed. Full matrix measurements and tagged-baseline qualification are **NOT RUN**.

## First M3 gate trial

Open the [Smart Gate installer](https://alexknip-producer.github.io/compute-blackbox/?version=m3-gate-01). Confirm the label `COMPUTE 0.2.2 m3-gate-01` before writing. With Master at 50%, play one note, let it decay and tap FX to compare gate on and bypass. Expect `DMA16 48000`, a preserved picked attack and quieter idle noise with the gate on, and `RAW THRU` on bypass. Record both fault counts and any click, dropout or early tail cut. Physical result **NOT RUN**. Short HOME selects Attack or Release. The right and left footswitches increase and decrease the selected setting. The lowest position of each is AUTO. Hold HOME for two seconds for ROM recovery.

## Integrated M3 bench

The [m3-core-02 installer](https://alexknip-producer.github.io/compute-blackbox/?version=m3-core-02) loads the experimental 48 kHz/DMA16 image. **Tuner note display on the assembled Black Box — PASS.** The operator reported that the tuner displayed **A2**, operation seemed normal and the counter read **Faults 0**. The report did not include the running build ID, entry gesture, cent reading or a separate mute observation.

| Control | m3-core-02 behavior |
|---|---|
| PARA turn / push | Select Smart Gate, Tuner or USB Audio. Push to open. In settings, turn to a field, push to edit, turn to adjust, push to finish. The Gate On/Off field toggles directly. |
| Smart Gate → Threshold | AUTO follows the noise floor. The 25 fixed opening levels run from −84 to −12 dBFS in 3 dB steps. A higher value requires a louder input. Attack and Release each have their own AUTO setting. |
| Both footswitches | Hold together for 0.7 s to open or close the tuner. The settled physical outputs and USB guitar send are silent. Input monitoring for pitch stays active and USB streams keep their clocks. |
| FX / HOME | A short FX press toggles the gate during play. Tap HOME to return, or hold HOME to open the tuner. To enter ROM recovery from the running image hold HOME and FX together for two seconds. |
| Master | Controls the physical output level. At tuner exit the selected route returns at the current Master level. |

On the previous integrated m3-core-01 build the operator completed the gate/bypass listening check with **Faults 0**. Trying to open the tuner with HOME displayed **USB ROM RECOVERY**. Tuner entry failed on that attempt. The later A2 observation is recorded above. Instrument accuracy in cents and physical USB stream measurements remain open.

### Windows audio discovery

**Windows input and output discovery — PASS on the reported m3-core-03 install.** The owner confirmed that Hortator appeared in both Windows Sound lists and disappeared when the Black Box was unplugged. After the owner removed the Hortator entry, Windows displayed two COMPUTE BlackBox entries. The earlier MIDI-only discovery failure preceded this report. Physical capture and playback remain **NOT RUN**.

Both m3-core-03 and the FM-1 Hortator stereo firmware use the shared test VID:PID `1209:0001`. Their product strings are `COMPUTE BlackBox` and `Hortator` respectively. This is consistent with a retained Windows name. [Hortator stereo USB descriptors](https://github.com/DeadActive/hortator/blob/44c9ad4aa57bebf63f412bd552e57143c30b4065/firmware/src/usb_app.c#L166-L176)

**m3-core-04** presents the supported factory V21 application identity, `3654:7756` and product `BlackBox`, with Windows audio and MIDI functions. The updater still identifies the application as `BlackBox_970`. The read-only detection action is to open the flasher and identify the pedal without starting a write. Physical Windows naming and factory flasher detection on this build are **NOT RUN**. [Stock V21 reference](https://github.com/alexknip-producer/pitschmaschine/blob/fc2443d3aec6a6c734499fff5af0f26485000a82/docs/STOCK-FIRMWARE.md#152-usb) · [Build and compatibility evidence](evidence/m3-core-04-usb.txt)

### Extended USB bench

Use the following procedures to qualify the indicated audio features once the host can open the streams. Physical 44.1 kHz compatibility is deferred.

1. On the assembled pedal record the package, USB host/driver, DAW, RME clock, levels, routing, firmware ID and initial counters. Set Master to 50%, Output to Analog and USB send to Raw DI. Verify both channels in bypass and with the gate active. In the tuner verify silent physical outputs and USB capture, then close it and verify both channels return. The integrated image also offers a post-gate send. Output set to USB return selects the reamp source in place of the analog input. USB capture always comes from the pedal input side, which prevents a digital return-to-send loop.
2. For each 44.1 and 48 kHz host session, open capture and playback independently and together. Supply distinct, nonperiodic stereo signals to USB playback and the pedal input. Check channel order, actual host sample counts, pitch, source isolation and absence of discontinuities. Repeat rate changes, alt-setting stops, cable removal, replug and suspend/resume during play. Starve each direction separately and verify silence, a counted underrun and recovery using fresh samples. Preserve host logs and captures.

### Windows USB discovery before the m3-core-02 install

The installer verified the m3-core-02 package, then the operator clicked **Connect**. All four read-only identity attempts failed before the write stage. The operator power-cycled the pedal, left recovery, and reported that unplugging and replugging USB produced no visible device change in Windows Device Manager. The running build ID at the time of the attempts was not independently confirmed. These discovery attempts preceded the later tuner observation.

```text
[01:15:37] COMPUTE 0.2.2 m3-core-02 · SHA-256 60038865f63047817d7d4fb1c2b6de8b24ff9e9f4fc64896279beca359c2af0c
[01:15:43] No response (MIDI: SMK25V2-Bt-DAW, LoopBe Internal MIDI, SMK25V2-Bt, Keystation 61 MK3, MIDIIN2 (Keystation 61 MK3))
[01:16:02] No response (MIDI: SMK25V2-Bt-DAW, LoopBe Internal MIDI, SMK25V2-Bt, Keystation 61 MK3, MIDIIN2 (Keystation 61 MK3))
[01:16:12] No response (MIDI: SMK25V2-Bt-DAW, LoopBe Internal MIDI, SMK25V2-Bt, Keystation 61 MK3, MIDIIN2 (Keystation 61 MK3))
[01:16:27] No response (MIDI: SMK25V2-Bt-DAW, LoopBe Internal MIDI, SMK25V2-Bt, Keystation 61 MK3, MIDIIN2 (Keystation 61 MK3))
```

The operator moved the same pedal from a USB 2.0 port to a USB 3.0 port. Connect succeeded there and the update advanced to the loader transition. The page reported `Update stopped. the update loader did not appear`. This attempt ended before the installer sent the application write command. Physical loader enumeration, installation and the cause of the timeout remain **OPEN**. The MIDI names above are from the earlier USB 2.0 attempts. The normal COMPUTE images in that trial declared USB `1209:0001`. The independent JieLi boot ROM uses `4C4A:8057`. Either identifier can be checked on the assembled pedal without writing flash. [Pinned Black Box ROM identification](https://github.com/alexknip-producer/pitschmaschine/blob/fc2443d3aec6a6c734499fff5af0f26485000a82/docs/RESCUE.md)

### Deferred engineering measurements

Board probing and debugger access are outside the operator's scope. Internal timing remains OPEN. Rollback work is deferred until a release exists.

1. Use the M2 repeated perf/trace runs with gate, tuner, both streams, MIDI and LCD active. Record the stability of host SOF against I²S across cold starts. The debugger exposes `usb_audio.clock` (raw USB milliseconds, raw core frames, filtered Hz), the two stream steps/fills and error counters, `usb_missed_in`, `usb_capture_stalls` and `usb_bad_packets`. Freeze duty measurements at trial start/end. Capture hardware timing with simultaneous LRCK, both data lines and PC7 on the trace build.
2. Record `m3_response[mask]` for the interval from first DMA callback through the post-store sample. Mask bits 0–4 represent gate, tuner, capture, playback and return routing. Record `stats[5]`, `usb_irq_max`, `usb_irq_ticks`, `usb_irq_count` and the foreground `tuner_lag_max_ticks`. Compare the measured earliest boundary through actual ISR exit, including uncertainty, to 70% of the shorter of the nominal 333.33 µs and the measured ownership window. Apply the M2 continuity and repeatability criteria to both binaries. Verify boot mute, Master ramps, signed rails, CLIP clear/latch and physical update with the matched packages. Keep direct-calibrated RME onset/peak and LL 964 comparison open until the operator performs those captures.

Host reproduction uses `make check m3-dev m3-trace` followed by `build/host/m3-usb 1800000 clock-windows.csv`. The second argument saves every raw clock-estimator window. Record host results separately from qualified board measurements. [Matched target images](evidence/m3-targets.zip) · [M2 criteria](#m2-acceptance-and-rejection)

## Reported pedal results and deferred continuity test

1. The baseline photo shows COMPUTE 0.2.2 dma-start, RAW THRU, Master 50% (+0.0 dB), DMA64 44100 and Faults 0. The operator reports five clean starts. The operator deferred the tagged rollback and forward update. Physical rollback and HOME/ROM recovery remain **NOT RUN · OPEN**.
2. The operator reported normal operation on bench-perf-48000-64. The photo shows RAW THRU, DMA64 48000, Master 58% (+1.9 dB) and Faults 0.
3. The operator reports clean DMA32 audio and no audible clicks or dropouts on DMA16. Mono return exports for all three sizes and a digital source have been analyzed. The operator deferred the direct calibration. Keep the 2.000 ms DMA64-to-DMA16 difference as a relative measurement.
4. **Deferred, NOT RUN.** On the existing performance build select DMA16 48000 and start at Master 50%. Record the physical RME return for 30 minutes with a continuous, modest-level source. Record the initial and final fault counts. For a repeatable USB-MIDI workload import the [30-minute CC track](bench-assets/m2-midi-30min.mid) at 120 BPM and send it to the COMPUTE USB-MIDI port with MIDI clock disabled. It sends no events during minutes 0–15, then 50 CC16 messages per second on channel 1 during minutes 15–30. Sweep Master and return to 50% in both halves to exercise the LCD. Log any audible interruption, stall, fallback, reset, mode change or counter increase and its time. A clean run provides continuity evidence. Worst-case timing requires the separate trace and ownership measurements below.

### RME capture for the three nominal 48 kHz modes

Use the [48 kHz mono PCM stimulus](bench-assets/pulses-48k.wav) at a low output level. It contains 32 pulses over 10 seconds at −18 dBFS peak. Set the RME and DAW to 48 kHz. Disable loopback, effects, automatic delay compensation and input monitoring back to the stimulus outputs. Leave the buffer and all levels fixed. Split one line output to two inputs or send identical copies of the mono track to two physical line outputs at the same level. Record both physical inputs simultaneously into one stereo WAV, reference left, return right.

- Record a direct calibration with both legs connected directly to the interface inputs as `direct.wav`.
- Keep the reference leg in place. Insert pedal IN and its mono output into the return leg, set Master to 50% (+0.0 dB), and check that both input meters show unclipped pulses. Repeat the identical recording at DMA16, DMA64 and DMA32 using the existing bench image. A short HOME tap advances 16→64→32. Name each WAV for its actual DMA size and note the final fault count. Preserve leading and trailing silence and the relative alignment of the channels.
- Use the analyzer below with each capture and this 48 kHz calibration. Report these as analog onset and peak. The tagged baseline and LL 964 comparison use the separate procedure below.

The historical M2 procedure below records the original qualification plan. Qualify the exact image, board and workload. The tagged 0.1.0 uses ADR readback in its callback. Record its rollback and audio observations separately. Use matching 0.2.2 perf/trace builds for qualification of the correction. The archived 0.2.0 package hashes identify earlier firmware.

## Task 01 baseline and RME comparison

Hardware tests for this revision are **NOT RUN**. Record the pedal revision, original firmware/layout, package SHA-256, clock source, sample rates, channel used, interface model/driver, cabling and knob positions with each capture.

1. On a supported Black Box with recoverable LL 964, check the host dry run and save its identity and rollback package. Photograph each firmware's boot/version and diagnostics. Test cold power-on, warm reset and USB reconnection. Start with the monitor level down. Verify mute at 0% and a smooth level change to 50%. Confirm stable audio on the physical connectors and identify which jack contact carries each slot.
2. In the RME control panel set a fixed 44.1 kHz clock and fixed I/O reference levels. Disable TotalMix loopback, DSP, DAW monitoring into the stimulus bus, plugins and automatic delay compensation. Generate at least 30 isolated, modest-level band-limited pulses, spaced by at least 250 ms, with 200 ms leading and trailing silence. Verify the reference and return remain below clipping. Use the same buffer, gain, polarity, load and cables for every run.
3. Split one RME analog output. Feed one leg to input 1 as the reference. For calibration feed the other leg directly to input 2. Record the two inputs simultaneously as a stereo WAV with reference on the left and return on the right. Save as direct.wav. This removes fixed channel/cable skew. It does not measure the pedal.
4. Insert the pedal in the second leg. Connect its analog left/mono output to input 2. Leave the RME reference untouched. Measure LL 964 with effects, gate and USB routing bypassed, at a documented clean output level. Measure COMPUTE at Master 50% with its boot ramp complete. Adjust stimulus level before both runs if necessary. Save ll964.wav and compute.wav. Repeat each condition three times, including a cold power cycle. Record the final FAULTS value.
5. Install NumPy and SciPy in the analysis environment. Run the commands below. The first threshold crossing and the peak are reported separately after subtraction of the direct calibration skew. Repeat at -30 and -50 dB, inspect the waveforms and use cross-correlation to check ambiguous results. Report the median, P95, range, pulse count and any omitted or distorted pulse for each firmware. Save WAV, CSV, interface settings and exact build identifiers. Compare onset distributions without assuming an improvement over LL 964 at the same buffer size.

```sh
python3 tools/latency_wav.py ll964.wav --calibration direct.wav --threshold-db -40 > ll964.csv
python3 tools/latency_wav.py compute.wav --calibration direct.wav --threshold-db -40 > compute.csv
```

6. Check a calibrated low-level sine at 25%, 50%, 75% and 100%. Raise a signal at 75% or 100% through the PCM threshold. Check positive/negative half-waves, red CLIP, persistence after silence, a real knob change, repeated steady readings and relatch. A clipped ADC input alone at unity must leave CLIP clear. Document analog calibration separately. Test USB MIDI handshake and heavy LCD/knob activity during a 30-minute continuous capture. Check for repeats, dropouts or increasing DMA faults. Read maximum IRQ ticks with a debugger if available. Record LRCK, DAT0/DAT1 phase and inactive-half ownership with a logic analyzer where available.
7. With the amp/monitor turned down and a known-good rollback available, verify a normal install, reboot, handshake and rollback on the supported layout. Verify HOME hold and mask-ROM enumeration independently. Capture the result of each operation. Keep an incomplete physical test marked NOT RUN.

## Reproduce the software evidence

To reproduce the archived 0.2.0 inventory, use M2 handoff commit `1e4f26feb3e87c448e7dd413bec302755b577711`. From that checkout, use x86-64 Linux and the pinned compiler from README.md. The tagged reference and build outputs can live outside the M2 checkout.

```sh
git rev-parse HEAD 'task01-m0-m1^{commit}' origin/main
git worktree add --detach ../compute-task01 task01-m0-m1
make -C ../compute-task01 check
sha256sum ../compute-task01/build/{*.fwsc,manifest.json,COMPUTE-0.1.0.bin,compute.elf,ota.bin}
make check bench
python3 tools/m2_inventory.py > build/m2-artifacts.csv
diff -u docs/M2-ARTIFACTS.csv build/m2-artifacts.csv
python3 tests/test_latency_wav.py
for dir in build build/bench-*; do
    node tests/recovery.mjs ../pitsch-reference "$dir" > "$dir/recovery.log" || exit 1
done
"$JIELI_TOOLCHAIN/pi32v2/bin/clang" -target pi32v2 -S -emit-llvm -x ir firmware/hardware/sdk/iis.bc -o build/iis.ll
```

Set `JIELI_TOOLCHAIN` to the toolchain directory for the last command. The optional historical LL 964 comparison uses the archived reference pair. The default `node tests/recovery.mjs` uses the bundled COMPUTE 0.1.0 rollback pair. It simulates NOR on the host. To reproduce sanitizer runs after `make test`, use the following commands.

```sh
for suite in audio activation; do
    cc -std=c11 -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined \
        -fno-sanitize-recover=all -Wall -Wextra -Werror -Ifirmware/audio -Ibuild/host \
        firmware/audio/mode.c firmware/audio/raw.c tests/"$suite".c -lm -o build/host/"$suite"-san &&
        build/host/"$suite"-san || exit 1
done
```

## Artifacts and physical setup

1. Record board/PCB revision and photographs, recovered device layout with app start 0x4000, original identity, power supply, ADC/DAC top markings and validated part numbers, datasheet references, interface/driver, RME settings, analyzer model/sample rate/timebase uncertainty, probe locations, wiring, debugger and software versions. Archive every FWSC with its matching manifest, Git SHA, LCD build ID and SHA-256. A BlackBox_970 handshake is shared by the baseline and experiments.
2. Complete steps 1–7 above with the tagged package and known-good LL 964 for the physical exit record. Record each cold boot, update, rollback, HOME/ROM entry, knob value, both output contacts, CLIP persistence/clear/relatch and FAULTS. Demonstrate forward update after rollback. Measure analog gain as RMS output/input and relative to 50% with a low-level tone and fixed RME reference levels. Record the residual noise at 0%. Digital gains at 0/25/50/75/100% are 0, 0.25, 1, approximately 1.995 and 3.981. A converter or jack gain is a separate result.
3. Start M2 with the normal package. Then select the matching perf/trace package from the same source revision and record its hash. Each bench image cold-starts its named rate/size. On a running bench image, release HOME after 80–399 ms to cycle sizes 64→32→16→64, 400–799 ms to cycle in reverse, or 800–1,400 ms to toggle the rate at fixed size. Other releases below two seconds leave the stream running. Hold HOME for two seconds for ROM recovery. The default image has no short-press mode control. Photograph both the boot build ID and the current DMA/rate line. “FALLBACK ATTEMPTED” and “AUDIO STOPPED” are failure evidence even when sound later returns.
4. From the current diagnostic source, build and dry-run the 48/32 trace artifact with the commands below. Use the supported board, rollback route and physical install procedure in README.md when ready. Every perf/trace pair has its own hash. Use the perf image for the final listening and RME run.

```sh
sh tools/build.sh trace 48000-32
dir="$PWD/build/bench-trace-48000-32"
node tools/flash.mjs --dry-run --manifest "$dir/manifest.json" \
    --package "$dir/COMPUTE-0.2.2-bench-trace-48000-32-BlackBox.fwsc"
```

## Digital clocks, timing and continuity

Probe PA4 MCLK, PA5 BCLK, PA6 LRCK, PA8 DAT1/RX, PA7 DAT0/TX and PA9 amp enable against board ground. The trace image additionally pulses PC7 low during the ALNK C ISR. PC7 controls the button-light output enable on the pinned Black Box design and the lights can change during a trace run. Performance images leave PC7 high. Use enough analyzer bandwidth for the *measured* fastest clock (at least four samples per period, preferably ten) and include instrument uncertainty in ppm and phase estimates. Capture from before clock enable, during sustained audio, and across each switch.

- For each rate, capture at least a 100 ms clock window and repeat across cold starts. Export a transition CSV with seconds and 0/1 columns named `Time [s],LRCK,BCLK,MCLK`. Calculate measured frequencies, LRCK deviation, cycles per frame and min/max edge counts over complete frames. Inspect any ±1 edge ambiguity at coincident sampled edges using a faster capture. Check family bits at 0x10014, analog control 0x119A4, divider byte 0x12E0C and the actual ADC/DAC operating range and clock-ratio constraints. Record the configured sr_points and callback byte count. ADR0–3 and LEN are write-only on the WL82. Record MCLK polarity, ratios, BCLK sampling edge, LRCK polarity/slot order and DAT1 vs DAT0 edge phase. Compare rates before and after warm restart.
- Decode both I2S streams on a common timebase at unity after settling. Use a nonperiodic broadband input below the clamp to identify corresponding frame positions. Export sequential frames as `frame,rx_l,rx_r,tx_l,tx_r` with signed 24-bit decoded values. Check the observed frame lag and *every* aligned stereo sample, including both free/active bank phases. Archive decoder settings and the original analyzer session. Recheck physical contact mapping with independent channel excitation where accessible. The serial digital latency is measured lag divided by measured LRCK. Report the modeled two-half delay and the direct-calibrated RME analog onset/peak separately.
- Align half boundaries to LRCK using the startup/channel-enable capture, programmed half length, bank trace and decoded payload. Identify the RX/TX half-completion offset for split and combined IRQs, measure the shortest free-half window and the longest time from the **earliest relevant boundary** to completion of service. Include interrupt entry delay, pairing, DSP/gain, stores and epilogue. The rising PC7 edge bounds the stores. It precedes final ISR return. Bound the residual wrapper/exit time from the disassembly and a measured CPU clock or instruction trace. Preserve the synchronization reference and uncertainty. If boundary alignment, wrapper cost or ownership cannot be resolved, leave margin unqualified.
- With a pi32v2-capable debugger use the **matching ELF**. Record entry/exit snapshots of `stats[0..5]`, `active_mode`, `fallback_count`, `boot_log`, `fm1_crash` and, in trace images, `trace_count`, `trace`, `usb_irq_count`, `usb_irq_ticks`, `usb_irq_max`. For a GDB-compatible target use `p stats`, `p boot_log`, `p fm1_crash`, `p trace_count` and `dump binary memory trace.bin &trace (&trace + 1)`. Capture once at the end or use nonintrusive reads. A debugger halt during playback invalidates that timing trial. Perf images retain per-mode maxima and counters. The trace ring holds the last 64 callback records indexed by sequence modulo 64; it is diagnostic context for interpreting a sustained external capture.

```sh
python3 tools/m2_clocks.py clocks.csv --rate 48000 > rates.csv
python3 tools/m2_digital.py decoded-unity.csv > digital-lag.csv
"$JIELI_TOOLCHAIN/pi32v2/bin/nm" -n -S "$dir/compute.elf" > symbols.txt
"$JIELI_TOOLCHAIN/pi32v2/bin/objdump" -d "$dir/compute.elf" > target.asm
```

`first[RX/TX]` counts successful pairs in each callback order. A TX-first callback pre-silences its free half. `missing[RX/TX]` counts discarded unmatched opposite callbacks, `long_interval` counts gaps over 1.5 nominal periods, `repeated` counts repeated half addresses and `expired` counts pending work at or past the half-period pairing window. `bad_address` includes wrong lengths, callback addresses and inconsistent arena size. `active_reject` counts an ownership check that prevented access. `reclaimed` counts a written TX half observed active on the post-store check. `underruns` counts inferred unfilled/rejected pairs. Use serial continuity to detect any coalesced full cycles, audible repeats, active writes or underruns these software samples miss.

`max_irq_ticks` spans the vendor handler inside the ALNK C ISR. `max_service_ticks` spans first callback timestamp through the post-store bank sample on a successful pair, including delay between callbacks. `overruns` and `service_overruns` compare these respective durations with the active half period. TIMER4 ticks convert with the calibrated timer frequency (nominally 24 ticks/µs). Neither counter includes the full delay before IRQ entry. TIMER5 counters cover the C body of the 100 µs poll interrupt, including wall time if preempted. Report worst poll duration and interval duty from counter deltas; bound exclusive CPU use separately if nesting was observed. Archive IRQ priorities, USB traffic timestamps, LCD/control activity and PA9 mute duration. Boot-log starts span warm resets while retained RAM is valid. Record externally observed re-enumerations, power cycles, crash records and watchdog resets.

## M2 acceptance and rejection

These are proposed engineering thresholds for this qualification. Operator listening results and source-relative measurements are recorded in DEVELOPMENT-STATE.md. Full physical qualification remains open for every row. Numeric nominal budgets and the empty qualification table are in DEVELOPMENT-STATE.md.

| Test | Minimum evidence and acceptance | Reason |
|---|---|---|
| Clock/converters | Repeated cold/warm locks, LRCK within ±1,000 ppm of requested rate including uncertainty, 64 BCLK/frame, stable MCLK ratio valid for both identified converters, and compliance with any tighter documented tolerance. | A rate-family choice in software cannot establish converter compatibility. This gate allows for the historical 44,118 Hz clue (~408 ppm) while discriminating the two clock families. |
| CPU0 deadline | Worst boundary-to-end-of-service response including uncertainty ≤70% of the shorter of the nominal period and shortest **measured** ownership window. Record maximum ticks and µs, window, absolute slack and slack %. Validate both trace and perf under the same load. Use nonintrusive instruction/bus trace for the unmarked perf ISR or establish a conservative independently verified bound for that binary. | Reserve ≥30% for interrupt phasing, cache and unobserved jitter. A mean or the C ISR maximum alone cannot bound completion. |
| Continuity | Zero new missed/repeated halves, invalid/out-of-window pairs, bank reclaims/active writes, overruns, underruns, unexplained resets, digital mismatches or audible glitches during sustained playback. Both callback orders are valid. Zero unexpected fallback or stall. | A repeated half can sound acceptable on a periodic test signal. Ordered stereo comparison detects sample corruption. |
| Workload and repeatability | Per mode, at least three independent 30-minute perf runs, repeat with trace load, 20 cold starts and 100 activations into the mode. Include unity, boost/clamp, repeated gain ramps, real LCD updates and idle/busy USB-MIDI. Log actual MIDI traffic and time spent at each load. | Phasing, control IRQ bursts, warm caches and rate changes exercise different worst cases. |
| Switching | Both TX banks and drained serializer silent before stop, no stale RX/TX across restart, PA9 muted until both new halves have progressed. Verify clean waveform and ≤100 ms normal interruption, including 30 ms settling, gain ramps and UI cadence. Induce a failed start under controlled conditions and verify single baseline retry or muted recovery. | Each software silence wait is bounded at 12 ms. The analog interruption and fallback must be checked independently. |
| Latency and gains | At least 30 pulses per capture, three captures per condition. Record median/P95/range of calibrated onset and peak at −30/−40/−50 dB, and actual signed digital equality at 50%. Resolve any discrepancy between predicted and measured frame timing before admitting the mode. | Analog filters, analog levels and RX/TX phase can shift RME onset. The model does not predict analog calibration. |

At each fixed rate, use forward and reverse size gestures for every ordered size pair. At each fixed size, toggle the clock family both ways. Cold-start each combination from its named bench image. Record source and actual destination at every activation, and restart counters/capture bookkeeping by taking deltas. Exercise bursts and sustained USB-MIDI control traffic while changing Master across all five landmarks. USB Audio and BLE have no running service here. M3 and M9 must repeat the workload-specific tests with their real endpoints/radio IRQs before such workloads can share a qualified row.

Archive by board/build/rate/frames/run. Include original analyzer sessions, clock CSV, decoded stereo, synchronized IRQ and PA9 traces, debugger snapshots, raw direct/LL964/COMPUTE WAVs, derived CSV and stderr summaries, annotated failures, workload/service settings, installer transcript, tool versions and `sha256sum` of every file. Link an immutable capture location and hashes in the corresponding matrix row. Only reviewed passing rows may populate the workload's compatibility mask and measured timing entries. A missing record keeps the row unavailable.
