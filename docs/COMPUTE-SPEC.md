# COMPUTE — Master Development Specification

**Project:** COMPUTE  
**Repository:** `alexknip-producer/compute-blackbox`  
**Default branch:** `main`  
**Initial version:** `0.1.0`  
**Hardware:** M-VAVE Black Box / JieLi AC791N  
**Architecture:** Low Latency Modular Graph Engine  
**Source reference:** `alexknip-producer/pitschmaschine`, branch `experiment/low-latency`

**Document status:** Master specification. This document describes the complete project and its milestones. It does not authorize implementation of all milestones at once.

---

# 1. Purpose

COMPUTE is a new, independent firmware platform built around an extremely low-latency modular audio engine.

The earlier Pitschmaschine firmware is an experimental predecessor and source of hardware research, not a compatibility target.

COMPUTE must support adding new audio effects, MIDI processors, analyzers and generators as independent executable LLFX modules, without rebuilding or reflashing the main firmware.

The architecture must prioritize:

1. Minimum practical ADC-to-DAC latency.
2. Reliable real-time execution.
3. Modular DSP and independently installable effects.
4. Predictable resource management.
5. Flexible signal routing.
6. USB Audio and MIDI connectivity.
7. Long-term binary compatibility for third-party developers.

Old Pitschmaschine presets, effect identifiers, DSP structure and Black Box factory presets do not need to be supported.

# 2. Repository and development organization

Create a **new standalone GitHub repository**:

`alexknip-producer/compute-blackbox`

Do not create a `COMPUTE` branch in the old repository.

Do not modify the original Pitschmaschine repository.

Use its current `experiment/low-latency` branch as a reference and source of selected components. Record the exact source commit SHA.

Prefer a clean repository history. Import only the source components needed for COMPUTE, retaining their applicable licenses and attribution. Do not copy historic firmware packages, binaries, assets or legacy effect catalogs unless justified.

Initial repository structure should evolve toward:

```text
compute-blackbox/
  firmware/
    core/
    audio/
    hardware/
    usb/
    ble/
    midi/
    storage/
  engine/
    graph/
    scheduler/
    memory/
  sdk/
    llfx/
  modules/
    examples/
    experimental/
  web/
    editor/
    catalog/
  tests/
  tools/
  docs/
    COMPUTE-SPEC.md
    ROADMAP.md
    DEVELOPMENT-STATE.md
    HANDOFF.md
```

This layout is an architectural target, not a requirement to create empty placeholders for all future components.

The firmware must identify itself as **COMPUTE**, beginning at version `0.1.0`.

# 3. Audio Core

The Audio Core must be independent of all optional DSP effects.

Mandatory built-in subsystems:

- I2S, ADC/DAC and DMA.
- RAW THRU.
- Master Volume.
- Master Clip monitoring.
- Smart Gate.
- Chromatic tuner, A4 = 440 Hz. On activation, fade both physical outputs and the guitar USB capture send to silence while continuing to detect pitch from RAW INPUT. On exit, restore the selected routes and current Master setting smoothly.
- Audio scheduler.
- USB Audio.
- USB-MIDI.
- BLE-MIDI and control.
- Module Manager.
- Preset Manager.
- Diagnostics and recovery.

These components may be implemented over several milestones. They do not all need to exist in version 0.1.0.

No conventional overdrive, amplifier, chorus, delay, reverb, pitch shifter or NAM processing should be permanently embedded in Audio Core.

When no optional modules are active, input must travel through the shortest valid digital route.

RAW THRU must not pass through an empty DSP graph, unnecessary floating-point conversions or unused processing stages.

An analog hardware bypass is not assumed to exist.

# 4. Audio sample rate and buffering

Target internal sample rate: **48 kHz**, subject to hardware verification.

Initial reference configuration: 44.1 kHz, 64-frame DMA half-buffer, 24-bit I2S audio.

Planned runtime-selectable DMA sizes:

| Mode | Frames | Intended use |
|---|---:|---|
| Ultra LL | 16 | RAW THRU and very light processing |
| Standard LL | 32 | Common effect chains |
| Extended LL | 64 | Heavy effects and pipelines |

These are development targets, not claims of currently supported hardware configurations.

The engine selects the smallest proven safe DMA size when activating a preset.

Do not dynamically resize DMA in response to every short CPU load spike.

Switching buffer sizes may use a short mute and audio restart when required.

The selected size must reflect:

- Module compatibility.
- Worst-case execution time.
- CPU0/CPU1 load.
- USB and BLE interrupt activity.
- Graph dependencies.
- Internal buffering requirements.
- Available safety margin.

A module's CPU cost and its algorithmic latency are distinct from the Core's DMA latency.

Do not automatically add one DMA period for every effect.

Measure real latency separately from the theoretical buffer calculation.

### M2 implementation decision

Activation accepts a workload's compatible rate/size mask and reviewed worst-case response for each candidate on the relevant board and service configuration. The initial admission budget uses at most 70% of the smaller of the nominal half period and the shortest physically measured ownership window. Select the fewest compatible frames, breaking ties by shorter nominal digital latency. A row requires the clock, converter, continuity, stress and restart evidence in the bench procedure. USB Audio and BLE need their own workload qualification as they enter service.

Task 02 ships an empty qualification table. The normal startup route remains the original nominal 44.1 kHz / 64 frames. A separate bench build exposes controlled rate and size changes. Activation drains silent banks, mutes the amp, stops and closes the driver, checks the new ring geometry and restarts from silence with fresh pairing state. Reconfiguration failure permits one retry of baseline RAW THRU, with the amp held muted on a failed retry. [Bench qualification](BENCH.md) · [Evidence matrix](DEVELOPMENT-STATE.md)

Formal M3 workload qualification uses a RAW THRU configuration that has passed M2 on the target board. The owner authorized experimental M3 development at 48 kHz/DMA16 following the RAW THRU listening checks while M2 exit remains open. Qualifying USB Audio on that configuration requires a workload-specific response and ownership measurement with streaming, MIDI and LCD active. USB ASRC tracks the measured USB and core clock rates while the analog route runs at its qualified rate. The Task 03 review found zero qualified RAW THRU configurations. [Task 03 decision](DEVELOPMENT-STATE.md#task-03-entry-decision)

# 5. Master Volume

Replace the existing master-volume implementation.

Required scale:

| Master | Gain |
|---|---|
| 0% | Mute |
| 25% | Approximately -12 dB |
| 50% | Exactly 0 dB, gain = 1 |
| 75% | +6 dB |
| 100% | +12 dB |

Suggested initial mapping:

For `0 < p <= 50`:

`gain = (p / 50)^2`

For `50 < p <= 100`:

`gain = 10^(12 * (p - 50) / 50 / 20)`

At `p = 0`, gain is exactly zero.

Smooth gain changes without introducing an additional audio buffer.

At 50%, the digital RAW THRU path should preserve unity gain. Do not silently retain the predecessor's internal 0.5 input attenuation.

Any necessary analog or hardware calibration must be explicit, measured and documented separately from Master Volume.

## No output soft clipping

Remove the previous soft-knee output curve entirely.

Master must not add hidden compression, saturation, limiting or sound coloration.

Before writing PCM, only the required final hard saturation/clamp to the valid signed 24-bit output range is allowed.

Integer wraparound is unacceptable.

## Master Clip indicator

Add a red latched `CLIP` indicator.

- Detect a genuine output-range exceedance after Master gain and before final PCM clamp.
- Do not trigger at the previous soft-knee threshold.
- Do not respond to CPU load or upstream clip flags.
- Latch the indication after the first actual exceedance.
- Clear it whenever the user changes the Master value.
- If clipping occurs again after the change, immediately latch it again.
- Do not clear the flag merely because the instantaneous signal becomes quiet.
- Use the actual post-Master sample for detection.
- For multichannel output, detect clipping on either channel.

The indication must be race-free between control updates and audio processing.

# 6. Smart Gate

Implement a standalone adaptive musical noise gate/expander inspired by the behavioral goals of ISP Decimator.

Do not reproduce proprietary algorithms.

The user interface should remain simple:

- Gate On/Off.
- Threshold. The leftmost position is **AUTO** (adaptive noise floor, default). Turning up selects a fixed peak level from −84 to −12 dBFS in 3 dB steps.
- Attack.
- Release.

There must be **no visible Hysteresis control**.

There must be no separate Auto/Manual switch.

The leftmost position of each Attack and Release control is **AUTO**. The two controls are independent.

A fixed Threshold sets the level that opens the gate. Closing hysteresis, hold and noise-floor estimation remain automatic. Attack and Release retain their independent AUTO choices at every Threshold setting.

Avoid lookahead buffering.

The detector should be able to monitor RAW INPUT even when Gate processes audio elsewhere in the graph.

The algorithm must preserve guitar attack and natural note decay as far as practical, without pumping or rapid open/close oscillations.

# 7. LL Modular Graph Engine

COMPUTE must not be restricted to a linear effect chain.

The engine architecture must support:

- Serial effect processing.
- Parallel audio branches.
- Sidechains.
- Direct access to RAW INPUT.
- Auxiliary signal inputs.
- USB RETURN as a graph source.
- MIDI event input/output.
- Analyzers with no audio output.
- Audio generators.
- Multiple instances of the same installed LLFX.
- Graph latency tracking.
- Explicit branch mixing and latency compensation where needed.

Planned logical ports:

`MAIN_IN`, `RAW_INPUT`, `POST_GATE`, `AUX_IN`, `USB_RETURN`, `MIDI_EVENTS`.

Port and connection definitions must be extensible.

A module uses only its declared connections.

Default graph scheduling should prohibit uncontrolled cycles. Feedback must occur inside effects or through explicitly supported delayed graph nodes.

The audio graph is prepared outside the real-time processing callback.

No allocations, file access or graph reconstruction inside the audio callback.

Initially, the user-facing interface may remain a straightforward linear chain, even though the internal graph supports branches.

# 8. Multicore scheduling

Use the two AC791N cores without introducing an unnecessarily heavy operating system.

Logical roles:

**CPU0:** I2S/DMA supervisor, audio deadlines, critical control and system interrupts.

**CPU1:** DSP worker, processing active LLFX graphs and suitable parallel work.

Support three execution modes:

- `INLINE` — light processing on CPU0.
- `WORKER` — graph processing on CPU1 within the available audio deadline.
- `PIPELINE` — processing split or pipelined across cores, with explicit latency accounting.

The scheduler may choose different modes for different graphs.

Parallel audio branches do not necessarily require simultaneous CPU execution.

Use shared memory and explicit synchronization, with bounded waits and fault recovery.

Preserve a safe single-core path.

Do not assume that increasing CPU utilization is always desirable; sufficient worst-case headroom is mandatory.

# 9. LLFX module architecture

`.llfx` is the native installable effect/module format for COMPUTE.

Each LLFX must declare:

- Stable module ID.
- Module and ABI version.
- CPU compatibility.
- Supported sample rates.
- Supported processing block sizes.
- Audio ports and channel formats.
- MIDI/event ports.
- Parameter definitions.
- Persistent code/data requirements.
- Per-instance state requirements.
- Temporary buffer requirements.
- Algorithmic latency.
- Scheduling constraints.
- Module capabilities and limitations.

The engine must permit one shared executable image to back multiple independent instances, provided the module is reentrant.

Each instance must have separate mutable state and parameters.

Separate immutable data may be shared.

A module must not directly access undocumented hardware registers, write Flash, manage USB devices or block real-time processing.

## LLFX executable loader

Design for pi32v2 native code, with explicitly supported relocation/linkage mechanisms and a stable Host ABI.

Support placing critical processing routines in RAM and suitable auxiliary routines in XIP when safe.

Code addressability, memory alignment, cache behavior and cross-core synchronization must be addressed.

Native third-party binaries are not assumed to be sandboxed. Document the security limitations and enforce available validation.

## Third-party SDK

Publish:

- LLFX binary format specification.
- LLFX ABI documentation.
- Host API reference.
- Developer guide.
- Real-time programming guidelines.
- Memory and latency guidelines.
- Packaging and publishing instructions.
- Example modules.
- Validation and benchmarking tools.

Maintain explicit ABI major/minor versions.

# 10. LLFX storage and installation

Installed modules are stored in Flash.

Only code and state needed by the active graph should occupy the relevant RAM pools.

Use resource-aware allocation and reuse of shared code.

Provide a robust module catalog with stable IDs, versions, checksums and installation state.

Flash writes are allowed to interrupt audio.

Installation must use Soft Mute:

1. Validate incoming package.
2. Fade audio to silence.
3. Ensure DMA output contains silence.
4. Stop conflicting DSP work.
5. Perform Flash operations safely.
6. Verify written data.
7. Commit the new catalog state.
8. Resume and fade in.

Power loss during installation must not destroy the currently valid firmware or previously installed modules.

# 11. USB Audio and MIDI

USB Audio remains a mandatory Core feature.

The device should support DAW operation at both 44.1 and 48 kHz.

Core sample rate must not change merely because a DAW session uses a different rate.

Use asynchronous sample-rate conversion as required for USB input and output, including independent clock drift.

USB resampling must be isolated from the normal analog input/output path.

When no USB audio stream is active, avoid unnecessary resampling CPU work.

Provide USB SEND, USB RETURN, DI recording and reamping capability.

Avoid unwanted feedback loops in routing.

Keep USB-MIDI and the web editor connection operational.

## Bluetooth

Preserve:

- BLE-MIDI Peripheral.
- BLE-MIDI Central for external footswitches.
- MIDI CC/PC and learn.
- Bidirectional editing/control where supported.

Remove Bluetooth Audio, A2DP and SBC.

Do not assume that removing Bluetooth Audio eliminates the resource cost of BLE-MIDI.

# 12. Presets — LLP

Create an entirely new preset format called LLP.

It stores:

- Preset ID/name/version.
- LLFX IDs and versions.
- Distinct instance IDs.
- Parameters and enabled states.
- Graph connections.
- Master/Gate configuration.
- MIDI mappings.
- Routing and latency requirements.

If a preset references a missing LLFX, skip its audio execution and display `Missing Module`.

Preserve the missing module's identity, graph position and parameters, including when saving again.

Distinguish missing modules, incompatible ABI and insufficient resources.

No migration from the old preset formats is required.

# 13. Web Editor and online catalog

Reuse suitable UI and transport concepts from the Pitschmaschine web editor, but replace its static effect catalog with module-driven metadata.

Required functions:

- Display installed LLFX modules.
- Install local `.llfx`.
- Download `.llfx` from a GitHub-hosted catalog.
- Update/remove modules.
- Edit parameters and effect chains.
- Manage LLP presets.
- Show missing modules.
- Display DSP load, RAM, Flash and latency estimates.

The computer/browser retrieves packages through HTTPS. The pedal receives them over USB-MIDI/SysEx.

The pedal itself does not need network access.

Do not require a firmware rebuild when publishing a new effect.

# 14. Future NAM and IR

NAM and cabinet convolution are external LLFX functionality, not permanent Core features.

Keep executable engines separate from model/profile data when useful.

Allow containers or companion data packs containing multiple NAM profiles or cabinet responses.

First NAM target: the already studied A2-Lite architecture.

Later extensions may introduce specialized multicore scheduling and heavier models.

Do not implement a separate Spatial IR system now.

Long cabinet impulse responses containing room information may be implemented later inside an LLFX with its own buffering.

# 15. Engineering and testing principles

- Never compromise the existing repository while building COMPUTE.
- Preserve recovery mechanisms and valid Flash layout.
- Do not make physical performance claims from host-only tests.
- Measure worst-case execution time, not just average DSP load.
- Detect dropped/repeated DMA blocks and scheduling overruns.
- Preserve an emergency fallback path.
- Keep audio processing free of blocking allocation and Flash operations.
- Test USB Audio and BLE-MIDI together under realistic load.
- Keep hardware-dependent assumptions explicit.
- Preserve required open-source licenses and notices.
- Stop at the boundary of the currently assigned milestone.

---

# 16. Development roadmap and recommended models

Model recommendations assume the following available choices:

- **GPT-6.2 Sol:** routine implementation, clear API work, UI and tests.
- **GPT-6.2 Astra:** complex architecture, real-time scheduling, firmware, executable loading and advanced DSP.

Reasoning effort is a suggested starting point, not a guarantee of success. Reassess it using actual results at each stage.

| Milestone | Main result | Recommended model | Effort |
|---|---|---|---|
| M0 — Foundation | Standalone repository, audit, build, documents | GPT-6.2 Sol | High |
| M1 — Minimal Audio | RAW THRU, new Master, Clip, stable DMA64 | GPT-6.2 Astra | High |
| M2 — Adaptive Latency | 48 kHz tests, DMA32/16, deadline analysis | GPT-6.2 Astra | Extra High |
| M3 — Core Services | Smart Gate, tuner, USB Audio/ASRC | GPT-6.2 Astra | High |
| M4 — LL Graph | Multi-input graph, routing, multicore scheduling | GPT-6.2 Astra | Extra High |
| M5 — LLFX Runtime | ABI, native loader, SDK, executable Gain | GPT-6.2 Astra | Extra High |
| M6 — Module Storage | Flash catalog, RAM manager, atomic installs | GPT-6.2 Astra | High |
| M7 — LLP Presets | New serialization, missing modules, graph restore | GPT-6.2 Sol | High |
| M8 — Web Editor | Modular editor, GitHub catalog, package uploads | GPT-6.2 Sol | High |
| M9 — BLE & MIDI | BLE-only stack, controls, editor, MIDI routing | GPT-6.2 Astra | High |
| M10 — Test Effects | Klon, Chorus, Digital Delay, MIDI Tracker | GPT-6.2 Sol | High |
| M11 — NAM & IR | A2-Lite, cabinet IR, heavy DSP scheduling | GPT-6.2 Astra | Extra High |
| M12 — Stabilization | Stress tests, public SDK, release preparation | GPT-6.2 Astra | Extra High |

M0 and M1 may be executed together as the first development task, using GPT-6.2 Astra / High.

## Milestone exit criteria

**M0:** New independent repository exists; source provenance and applicable licenses are documented; build and tests are reproducible.

**M1:** Minimal firmware builds and provides RAW THRU at 44.1 kHz/DMA64; Master and Clip behavior pass automated tests; hardware validation requirements are documented.

**M2:** Each supported sample rate and DMA size has reproducible hardware evidence; unsafe configurations are not exposed as supported.

**M3:** Gate and tuner operate independently of optional effects; USB Audio 44.1/48 integration is tested without contaminating the normal analog signal path.

**M4:** Multiple audio sources and parallel graph branches can be processed correctly, including two instances of one module and an independent Raw DI analyzer.

**M5:** An independently built LLFX executable can be validated, loaded and run without rebuilding firmware.

**M6:** LLFX modules can be installed/removed safely; interrupted installations preserve valid firmware and previously installed modules.

**M7:** LLP presets round-trip reliably, preserving unavailable modules and their parameters.

**M8:** A user can install a module from local storage or a trusted GitHub catalog through the web editor.

**M9:** USB Audio and BLE-MIDI operation coexist without unacceptable audio interruptions or overload.

**M10:** Four test modules exercise serial/parallel audio, shared code, separate instance states, delay memory and MIDI output.

**M11:** NAM and IR run as independently installable modules; their inactive states do not consume Core DSP memory.

**M12:** The system passes release stress/regression tests, has documented limitations and a usable third-party SDK.

---

# 17. Persistent project state and handoff rules

Different milestones should normally run in **separate Codex chats**.

The GitHub repository, rather than a chat's history, is the authoritative source of project state.

Maintain these files:

- `docs/COMPUTE-SPEC.md`: architectural decisions.
- `docs/ROADMAP.md`: milestones and exit criteria.
- `docs/DEVELOPMENT-STATE.md`: implemented and verified functionality.
- `docs/HANDOFF.md`: latest completed stage, known issues and next-stage instructions.

After every milestone:

1. Commit completed work.
2. Run available tests and record results.
3. Update all affected documentation.
4. Record limitations and unverified assumptions.
5. Record the final commit SHA and build artifact identifiers.
6. Describe the next milestone and its prerequisites.
7. **Explicitly recommend the model and reasoning effort for the next milestone**, adjusting the recommendation if new technical risks were discovered.
8. Provide a ready-to-copy prompt for the next Codex chat.
9. Do not start the next milestone without a new user request.

Required end-of-stage report format:

```text
COMPUTE — MILESTONE REPORT

Completed:
Branch / commit:
Build result:
Tests passed:
Hardware verification:
Known issues:
Memory / performance:
Documentation updated:

NEXT MILESTONE:
Scope:
Prerequisites:
Recommended model:
Recommended reasoning effort:
Reason for recommendation:
Ready-to-run next prompt:
```

If an important test fails, do not mark the milestone complete. Report the blocker and recommend an appropriate model/effort for debugging instead.

If the recommended model is unavailable, choose the strongest available suitable coding model and explicitly state the substitution.

---

# 18. First authorized development task

The first actual execution is **M0 + M1: Foundation & Minimal Audio Core**.

All later milestones in this document are architectural context only.

Do not begin M2, LLFX, NAM, graph routing, USB ASRC or effect migration during the first execution.

The first development task is supplied separately and takes precedence over this document for immediate scope.

The final goal is a compact, stable COMPUTE Core that can eventually host independently distributed LLFX modules without requiring firmware modifications for each new effect.
