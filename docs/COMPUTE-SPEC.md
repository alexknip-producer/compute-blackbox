# COMPUTE — Master Development Specification

**Project:** COMPUTE  
**Repository:** `alexknip-producer/compute-blackbox`  
**Default branch:** `main`  
**Initial version:** `0.1.0`  
**Hardware:** M-VAVE Black Box / JieLi AC791N  
**Architecture:** LL Modular Engine — synchronous low-latency DSP graph with dedicated worker profiles  
**Hardware and firmware reference:** [Pitschmaschine / Ettorebox at fc2443d](https://github.com/alexknip-producer/pitschmaschine/tree/fc2443d3aec6a6c734499fff5af0f26485000a82)

**Architecture and original development specification.** This is a design and acceptance document, not a feature availability list. The current M8 implementation already includes the 48 kHz modular graph, persistent LLFX library, scenes, editor/Copilot, micro presets and experimental NAM/IR support. Refer to the [current roadmap](ROADMAP.md), [player controls](LLP.md) and [SDK](../sdk/llfx/README.md) for implemented behavior. Historical milestone dependencies and physical release gates below are intentionally retained.

---

# 1. Purpose

COMPUTE turns a supported M-VAVE Black Box into a modular guitar pedal and USB recording interface. A guitarist can install it from the browser, plug into an amp, tune silently, set the gate and play. From a computer they can record a dry take, play it back through the pedal, install a new effect, dial in a sound and recall it after power-up.

KENTAUR was the first independently built effect in M5. M6 introduced persistent module installation, M7 added preset recall and M8 developed the browser editor and live performance controls. The architecture is intended to accept compatible new effects without rebuilding the firmware. Current LLFX profiles also cover tempo-aware, pitch, formant, granular and multicore processing. MIDI processors, analyzers and generators are part of the wider design scope; refer to the current roadmap rather than inferring their availability from this specification.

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

Develop in `alexknip-producer/compute-blackbox`. For a function already present on this hardware, start with the implementation in the pinned, read-only Pitschmaschine tree. Reuse the board setup, front-panel gestures, tuner resources, USB transport, update loader and installer wherever they meet the product requirement. Keep upstream files read-only and adapt the relevant source in COMPUTE. Preserve licenses and record the source paths in [NOTICE](../NOTICE.md).

Keep familiar Black Box controls. Turn and press PARA to navigate settings. Hold both footswitches to tune hands-free and fade the guitar to silence. Keep recovery on a distinct gesture. Where COMPUTE needs different behavior, identify the specific difference and confine new code to it. Examples include exact unity RAW THRU, a selectable dry USB send and the 48 kHz core.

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

Develop the current pedal at **48 kHz / DMA16**, with 24-bit I2S audio. This is the fixed startup profile for `make m3-dev`. The owner heard clean RAW THRU at that setting. The original 44.1 kHz / DMA64 build remains the historical baseline. Carry the existing results forward when working on controls, the installer, USB discovery and other features.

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

Formal qualification of a new workload for the adaptive selector requires measured processing margin on that configuration. For USB this includes streaming with MIDI and LCD active. Keep the selector table and its 70% budget intact. Developing and demonstrating a feature on the fixed experimental profile can proceed while formal M2 qualification is OPEN. Revisit the affected mode when clocking, DMA ownership or real-time work changes materially, or when a missed block or audible dropout needs diagnosis. A wider matrix is warranted when expanding the list of supported modes. [Task 03 decision](DEVELOPMENT-STATE.md#task-03-entry-decision)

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

## M5 first effect and pedal controls

Build KENTAUR as a separate `.llfx` with the SDK. Load it into the M4 guitar signal path without rebuilding or reflashing the Core. GAIN operates the dual-gang pot, TREBLE shapes the summed signal, LEVEL controls the wet output and MIX blends in the original dry signal before Master. Two instances of the same executable keep independent parameters and DSP state.

The effect screen reads names, controls and values from LLFX metadata so later modules can use the same screen. Show the selected effect, its active or bypassed state, and the selected parameter and value. Use the familiar PARA turn/push interaction to select and edit a parameter. A footswitch toggles bypass for the selected effect while retaining its settings. The two-footswitch tuner gesture remains available.

### RAW INPUT sidechain for LLFX

The synchronous CPU0 route borrows the completed I2S receive half before the Gate and effect chain. For each DSP slice, modules declaring RAW INPUT receive a read-only pointer to the corresponding stereo PCM24 words. The serial route and both parallel branches share that pointer. Gate and LLFX write to the separate transmit and route scratch buffers. The host sets up the borrowed slice only when the published route has a consumer. There is no PCM copy, additional audio buffer or new audio period.

The host expires the pointer when the synchronous call returns. CPU1 wet and split jobs cannot request it. Reamping follows the existing USB route. The input peak, attack and tuner services continue to read the physical input at their existing tap points. [LLFX manifest and SDK API](../sdk/llfx/README.md#raw-input-sidechain)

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

The first working USB Audio path is stereo recording and playback at **48 kHz on Windows**. With the normal M3 image running, plugging in the pedal must expose a recording input and a playback output in Windows Sound. A player can select the pedal in a DAW, record a dry guitar phrase, then hear that take through the pedal at the original pitch. USB-MIDI must remain available to the installer. A successful installer connection verifies the MIDI interface only. On the supported Black Box, use the factory V21 USB application VID/PID and product name so Windows and MIDI flashers can recognize the pedal. Identify the COMPUTE build on the pedal and in the installer. Keep the M-UPGRADE application model and update-loader handshake distinct.

Start from the audio-enabled configuration in the pinned fork. Compare its device and configuration descriptors, stream interfaces, endpoint setup and stream start sequence to the COMPUTE image. The donor documents an opt-in 44.1 kHz mode tested on macOS. COMPUTE should expose audio at startup and support a 48 kHz host. A missing Windows input or output is a firmware integration issue to investigate before asking for a recording. The exact cause must be established from evidence. [Upstream USB Audio implementation and tested hosts](https://github.com/alexknip-producer/pitschmaschine/blob/fc2443d3aec6a6c734499fff5af0f26485000a82/docs/USB-AUDIO.md)

44.1 kHz remains a host compatibility target for later qualification. Develop and accept the 48 kHz path first.

Core sample rate must not change merely because a DAW session uses a different rate.

Measure USB frame time against audio-core frames and use the measured rate difference to control asynchronous sample-rate conversion in capture and playback, even when both nominal rates are 48 kHz.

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

# 14. NAM and IR — original design requirements

NAM and cabinet convolution are external LLFX functionality, not permanent Core features.

Keep executable engines separate from model/profile data when useful.

Allow containers or companion data packs containing multiple NAM profiles or cabinet responses.

First NAM target: the already studied A2-Lite architecture.

Later extensions may introduce specialized multicore scheduling and heavier models.

Do not implement a separate Spatial IR system now.

Long cabinet impulse responses containing room information may be implemented later inside an LLFX with its own buffering.

# 15. Development and verification

Deliver the next action a player can actually perform. For a change to the playing experience, name the action and its observable result. If a prerequisite fails, work on that failure first. For example, a missing Windows recording input calls for inspection of the USB configuration before anyone spends time in a DAW.

| When | Work and evidence |
|---|---|
| Implement a feature | Build the installable package, exercise the changed path and run the existing automated checks. Use a focused regression check for a specific failure such as wraparound, an incorrect descriptor or a stuck mute. Reuse existing results for unaffected paths. |
| Offer an experimental build | The installer selects the latest published build and shows its build ID. Provide the direct link. The owner can try several changes together in one playing session when convenient. Between sessions, run software checks and mark outstanding physical results NOT RUN. Record observations from normal use against the build that was played. |
| Qualify a supported mode or a release claim | Measure the affected configuration on hardware. For real-time headroom, measure the longest response against the M2 budget. For an absolute analog latency claim, obtain a calibrated loopback. For a USB reliability claim, cover sustained drift, interruptions and recovery with MIDI and LCD active. Run BLE coexistence in M9. Keep missing results OPEN until that specific decision needs them. |

Preserve exact signed 24-bit unity in settled bypass, final signed PCM clamp, smooth Master changes, race-free CLIP, startup mute, safe flash layout and the update/recovery path. Audio callbacks use fixed storage and finish within their available buffer time. Keep workload admission checks in effect. A functional listening report can confirm a player action. Only timing evidence can establish the margin for a supported workload.

Developers own reproduction, automated checks, package identification and diagnosis. The owner's bench is the assembled Black Box, its controls, the host computer and optional external RME captures. Board probing and debugger traces are outside that scope. Physical rollback evaluation is deferred until a release exists.

# 16. Product delivery and milestone scope

Build toward a sound the player can create, save, recall and record. The [roadmap](ROADMAP.md) gives each milestone a deliverable and identifies the current blocker. These are the dependencies along that path.

- **Play, tune and record (M1–M3).** Keep the direct guitar path usable while adding the gate, silent tuner and USB recording. M2 supplies mode selection and the engineering criteria for advertising lower-latency configurations. The owner has authorized M3 development at 48 kHz / DMA16 while formal M2 exit is OPEN.
- **Play KENTAUR (M4–M5).** M4 connects an optional processor chain to the live guitar path. M5 delivers KENTAUR through the executable loader and exposes its controls on the pedal. Analog graph development can start while physical USB streaming is deferred. Resume USB verification when integrating USB RETURN. The formal M4 handoff follows owner confirmation of the M3 functional exit.
- **Keep and share a sound (M6–M8).** Install a module in flash, save and recall its settings and routing, and perform the same workflow from the web editor. A missing module keeps its identity and settings in the preset.
- **Extend the instrument (M9–M11).** Control it over MIDI/BLE, add Chorus, Digital Delay and MIDI Tracker in M10, then add NAM and cabinet IR as installable modules.
- **Release (M12).** Publish an installable build, supported configurations and known limits, with evidence for the stability, compatibility and latency claims made for that release.

## Milestone exit criteria

The M3 functional exit is a gate the player can switch in and out, hands-free silent tuning with a return to playing, and a Windows 48 kHz dry recording that plays back through the pedal with USB-MIDI still available. Credit existing observations toward the parts they demonstrate. The owner confirms this result on the assembled pedal before handoff to M4. Physical 44.1 kHz host compatibility, calibrated analog latency and qualification of additional DMA modes are tracked independently. The [roadmap](ROADMAP.md) carries the deliverables for the other milestones.

# 17. Project state and handoff

Record the working build, the last observed user-visible result, the first unresolved failure and the developer's next action in [HANDOFF.md](HANDOFF.md). Keep commands, source revisions, build IDs, package SHA-256, conditions and raw measurements for the work actually performed in [DEVELOPMENT-STATE.md](DEVELOPMENT-STATE.md) or its linked evidence. [BENCH.md](BENCH.md) holds physical observations and the procedures needed to qualify a claim. Reuse those records across builds where the relevant path is unchanged. Update the affected record when the result or decision changes.
