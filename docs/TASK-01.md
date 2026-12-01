# COMPUTE 0.1.0 — Development Task 01
## M0 + M1: Repository Foundation & Minimal Audio Core

> **Archived initial development brief.** This task describes the original project foundation, not work to execute on the current repository. COMPUTE has progressed to M8. See the [current roadmap](ROADMAP.md) and [project overview](../README.md) for the active architecture and development priorities. The original task is retained below for historical context.

**Recommended model:** GPT-6.2 Astra  
**Reasoning effort:** High  
**Repository to create:** `alexknip-producer/compute-blackbox`  
**Source reference:** `alexknip-producer/pitschmaschine`, branch `experiment/low-latency`

## Mission

Create a new, independent firmware project named **COMPUTE** for the M-VAVE Black Box.

The goal of this first task is a clean, low-latency, verifiable audio foundation, ready for the subsequent modular DSP architecture.

Implement only milestones M0 and M1.

Do not implement all future functionality described below.

### Critical repository instruction

Create a **new GitHub repository** named:

`alexknip-producer/compute-blackbox`

Use `main` as its default branch.

Do not create a `COMPUTE` branch in the old repository.

Do not modify or push changes to `alexknip-producer/pitschmaschine`.

The previous repository is a read-only reference.

If GitHub permissions do not allow creating the new repository, report the exact missing operation. Do not silently fall back to working in the old repository or claim that a new repository was created.

Use a clean project history, importing selected source files and retaining required license notices and attribution.

## 1. Study the current hardware implementation

Read the relevant code and documentation in the source repository:

```text
firmware/px_audio.h
firmware/px_aorder.h
firmware/openpocket.c
firmware/app.ld
firmware/build.sh
firmware/px_usb.h
firmware/px_uaudio.h
firmware/px_editor.h
firmware/px_midi_io.h

engine/px_dsp.h
engine/px_dsp.c

docs/LOW-LATENCY.md
docs/AUDIO-SDK.md
docs/HARDWARE-HANDBOOK.md
docs/STOCK-FIRMWARE.md
docs/USB-AUDIO.md
```

Determine:

- The exact RX-to-TX audio path.
- DMA half-buffer behavior.
- Callback ordering requirements.
- CPU0/CPU1 interactions.
- Dependencies on the existing monolithic DSP.
- Input and output scaling.
- Master Volume and soft clipping logic.
- Existing protective mute and recovery mechanisms.
- Available SRAM, RAMTEXT and Flash regions.
- Dependencies needed later for USB Audio, MIDI and BLE.

Record the exact source commit SHA in the new repository.

Do not assume that a working host test proves physical Black Box timing.

## 2. Create and configure COMPUTE

Initialize the new repository with the required sources, build tooling, licenses and minimum documentation.

Set:

- Firmware name: `COMPUTE`.
- Version: `0.1.0`.
- Project identity independent of Pitschmaschine.
- Distinct build outputs and firmware package names.
- Build and test instructions.

Preserve a compatible, recoverable firmware update path for the supported Black Box hardware.

Do not overwrite or redistribute the predecessor's firmware packages as if they were COMPUTE builds.

Create the following project-state documents:

```text
docs/COMPUTE-SPEC.md
docs/ROADMAP.md
docs/DEVELOPMENT-STATE.md
docs/HANDOFF.md
```

Populate them with the complete project vision, milestone plan and current implementation state.

These documents will carry context into future Codex chats.

## 3. Build the new minimal audio path

Remove the runtime dependency on the old monolithic `px_engine`.

The initial signal path must be:

```text
ADC
 ↓
RAW INPUT
 ↓
MASTER
 ↓
24-bit PCM output
 ↓
DAC
```

For this first milestone:

- Sample rate: 44.1 kHz.
- DMA half-buffer: 64 frames.
- Input/output: existing hardware 24-bit I2S format.
- No amp, drive, NAM, IR, delay or reverb DSP.
- No unnecessary additional audio buffering.
- No mandatory DSP processing on CPU1.

Retain the known-good DMA callback ordering logic or provide an equivalent verified replacement.

At Master = 50%, target exact unity digital transfer on the RAW THRU path, subject only to documented hardware channel mapping and PCM format requirements.

Do not retain unexplained 0.5 input scaling from the old firmware.

If hardware constraints require channel remapping or calibration, document them separately.

RAW THRU must not depend on active effects or a dummy monolithic DSP engine.

Preserve safe startup, mute, fault handling and recovery.

Do not implement DMA16, DMA32 or 48 kHz yet.

## 4. New Master Volume

Replace the old quadratic 0–100 Master mapping.

Required behavior:

| Setting | Gain |
|---|---|
| 0% | Mute |
| 25% | Approximately -12 dB |
| 50% | Exactly 0 dB |
| 75% | +6 dB |
| 100% | +12 dB |

Initial gain mapping:

```c
if (position == 0)
    gain = 0.0f;
else if (position <= 50)
    gain = powf(position / 50.0f, 2.0f);
else
    gain = powf(10.0f,
                (position - 50.0f)
                * 12.0f / 50.0f / 20.0f);
```

Avoid calling expensive mathematical functions for every sample: calculate target gains in the control path and smoothly apply them in the audio path.

At 50%, use an exact unity coefficient and avoid unnecessary processing where practical.

Ensure volume changes do not click.

Do not add another full audio buffer just to smooth Master.

### Completely remove output soft clipping

The former Pitschmaschine output soft knee must not exist in COMPUTE.

No compressor, saturation or automatic volume reduction on Master.

Only perform the final signed 24-bit PCM range clamp needed to prevent wraparound.

The sound below full scale must not be modified by a limiter.

## 5. Red Master Clip indicator

Implement a red, latched `CLIP` indicator on the device UI.

Requirements:

1. Detect an actual out-of-range value after Master gain and before final PCM saturation.
2. Do not flag values that are still representable and do not require clipping.
3. Do not flag earlier DSP saturation merely because it happened upstream.
4. Latch the indicator after an actual Master output clipping event.
5. Reset the latch whenever the physical or UI Master value actually changes.
6. Do not reset the latch when the same value is repeatedly reported.
7. If clipping happens again after the change, reactivate the indicator.
8. Do not reset due to silence, time passing or unrelated parameter changes.
9. Support both positive and negative excursions.
10. Ensure correct synchronization between audio processing and UI updates.

Avoid a race where an audio block processed with the previous Master setting incorrectly relatches Clip after the new setting has cleared it.

Use a generation counter or equivalent synchronization mechanism if necessary.

This indicator is distinct from DSP load, CPU overload, xrun and input clipping.

The red indication should be clearly visible without overwhelming the main screen.

## 6. Minimal UI and system integration

Create a simple COMPUTE 0.1.0 interface exposing:

- Firmware name/version.
- Master Volume.
- Master dB value.
- Red Master Clip status.
- Basic audio diagnostic status.
- Access to safe firmware recovery/update functionality.

Avoid carrying across the entire old effect-editing UI.

The future system will have its own dynamic LLFX interface.

Tuner and Smart Gate remain planned Core components. Retain useful independent source code when appropriate, but do not attempt to rebuild the finished Smart Gate during Task 01.

Preserve the future compatibility of hardware drivers and system interfaces with USB Audio, USB-MIDI and BLE-MIDI.

If a feature cannot function temporarily without the old DSP, record that as an integration task rather than rebuilding the monolith.

## 7. Build and validation

Build COMPUTE for the supported Black Box target.

Run available host tests and add tests for the new audio path.

Required tests:

- RAW THRU preserves sample order.
- DMA RX/TX callbacks work in both expected orders.
- No extra block is intentionally introduced.
- Master at 0% produces silence.
- Master at 50% is unity.
- Master at 100% produces +12 dB gain until PCM saturation.
- The gain mapping is continuous.
- No output soft knee remains.
- Master never wraps the signed 24-bit output range.
- Actual Master output clipping sets the CLIP latch.
- Changing Master clears the latch.
- A new clipping event relatches it.
- Repeating the same Master value does not clear it.
- Negative clipping is detected.
- Unrelated UI changes do not clear Master Clip.

Check memory layout, section sizes and firmware package integrity.

Compare Flash and RAM use against the original low-latency build.

When possible, test real hardware. Otherwise report hardware tests as **NOT RUN**, not passed.

Provide a reproducible RME measurement procedure for comparing COMPUTE RAW THRU with the Pitschmaschine LL reference.

## 8. Architecture preparation for future milestones

This section records the original M0/M1 brief. The [current milestone scope](ROADMAP.md#milestone-exit-criteria) tracks subsequent owner decisions.

Although only M0/M1 are authorized, ensure that this implementation does not obstruct these future requirements:

**M2 — Adaptive Latency**  
48 kHz hardware validation, DMA32 and DMA16, runtime selection of the smallest reliable audio buffer.

**M3 — Core Services**  
Smart Gate inspired by ISP Decimator behavior. Only Attack and Release controls; each leftmost position is AUTO. Tuner. USB Audio with independent 44.1/48 kHz ASRC, USB Return and reamping.

**M4 — LL Modular Graph**  
Serial/parallel audio branches, sidechains, RAW INPUT, AUX, USB RETURN, independent MIDI events, several instances of one effect and multicore scheduling.

**M5 — LLFX Runtime**  
Native installable `.llfx` modules, pi32v2 executable loader, stable ABI, SDK and independent packaging. First executable module: Gain.

**M6 — Module Manager**  
Dynamic RAM allocation, shared executable code, per-instance states, Flash installation with Soft Mute and safe recovery after interrupted writes.

**M7 — LLP Presets**  
New format with stable module and instance IDs. Skip missing effects but preserve their configuration and show warnings.

**M8 — Modular Web Editor**  
Dynamic effect catalog, local LLFX upload, GitHub-hosted online catalog, installation through the browser over USB-MIDI.

**M9 — BLE/MIDI Integration**  
BLE Peripheral/Central, wireless MIDI controllers, editor control and MIDI learn. Preserve USB Audio. Remove A2DP/Bluetooth Audio.

**M10 — Experimental Effects**  
Standalone Klon Drive, Chorus and Digital Delay LLFX, plus a RAW INPUT-based MIDI Tracker.

**M11 — NAM and IR**  
A2-Lite engine and cabinet convolution as installable LLFX, potentially with data packs containing multiple models.

**M12 — Stabilization & Public SDK**  
Full testing, documented ABI, developer guidelines and release preparation.

Do not implement any of these future milestones during Task 01.

## 9. Recommended models and reasoning effort

These recommendations form part of the future development plan.

| Stage | Model | Effort |
|---|---|---|
| M0 | GPT-6.2 Sol | High |
| M1 | GPT-6.2 Astra | High |
| M2 | GPT-6.2 Astra | Extra High |
| M3 | GPT-6.2 Astra | High |
| M4 | GPT-6.2 Astra | Extra High |
| M5 | GPT-6.2 Astra | Extra High |
| M6 | GPT-6.2 Astra | High |
| M7 | GPT-6.2 Sol | High |
| M8 | GPT-6.2 Sol | High |
| M9 | GPT-6.2 Astra | High |
| M10 | GPT-6.2 Sol | High |
| M11 | GPT-6.2 Astra | Extra High |
| M12 | GPT-6.2 Astra | Extra High |

For this combined M0/M1 execution, use **GPT-6.2 Astra / High**.

If Task 01 reveals unexpected memory, linker or audio scheduling failures, recommend Astra / Extra High for the focused debugging task before proceeding.

## 10. Completion requirements

Task 01 is complete only when:

- The new `compute-blackbox` repository exists.
- COMPUTE has an independent `main` branch and history.
- Original Pitschmaschine sources remain unchanged.
- The source revision and licenses are documented.
- COMPUTE 0.1.0 builds for the target.
- The minimal audio path no longer depends on `px_engine`.
- RAW THRU is implemented for DMA64 at 44.1 kHz.
- Master Volume follows the new gain curve.
- The output soft clipper has been removed.
- The red Master Clip indicator behaves as specified.
- Automated tests are provided and their results recorded.
- Firmware package and recovery compatibility have been checked.
- The four persistent architecture/handoff documents are populated.

Do not report hardware operation as confirmed without physical tests.

Do not start M2 automatically.

## 11. Required final report

Provide a concise but technically complete report:

```text
COMPUTE 0.1.0 — M0/M1 REPORT

Repository URL:
Branch:
Commit SHA:
Imported source commit:
Implemented:
Removed legacy dependencies:
Build status:
Automated tests:
Physical hardware tests:
Flash/RAM usage:
Measured or modeled latency:
Master/Clip verification:
Known defects:
Unverified assumptions:

DOCUMENTS UPDATED:
- COMPUTE-SPEC.md
- ROADMAP.md
- DEVELOPMENT-STATE.md
- HANDOFF.md

NEXT TASK:
M2 — Adaptive Low Latency

Recommended model:
GPT-6.2 Astra

Recommended effort:
Extra High

Reason:
The next stage requires hardware-clock investigation,
DMA callback timing, interrupt-load analysis,
and real-time validation of 32/16-frame operation.
```

Adjust the next-stage recommendation if the actual results justify a change.

Also provide a **complete ready-to-run prompt for M2** at the end of `docs/HANDOFF.md`, based on the verified state of the project.

This prompt must include all necessary requirements for M2, so the next Codex chat can proceed after reading the repository documents without asking the user to restate the original architectural discussions.

**Stop after Task 01.**
