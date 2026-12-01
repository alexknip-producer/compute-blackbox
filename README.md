# COMPUTE

**Low-latency modular firmware for the M-VAVE Black Box.**

*LL Modular Engine · LLFX · 48 kHz*

COMPUTE is an independent, open-source firmware project that turns a supported Black Box into a programmable guitar and bass effects processor. Its focus is on responsive playing, real-time DSP and a library of independently installable effects — from circuit-inspired amplifiers and drives to pitch sequencing, granular processing and formant synthesis.

Rather than packing every effect into a monolithic firmware image, COMPUTE separates the audio engine, performance controls, preset system and DSP modules. Install the effects you want, build your own signal chain and play it from the pedal.

**[Firmware installer](https://alexknip-producer.github.io/compute-blackbox/) · [Editor & LLFX library](https://alexknip-producer.github.io/compute-blackbox/editor.html) · [Copilot](https://alexknip-producer.github.io/compute-blackbox/editor.html#copilot) · [LLFX SDK](sdk/llfx/README.md)**

> **Development preview (pre-alpha).** The firmware reports version 0.2.2; individual M8 build IDs identify successive experimental packages. This is not a stable release. The installer currently offers development and diagnostic builds, and some combinations still require physical hardware validation. See [current status](docs/ROADMAP.md) and [known limitations](#hardware-and-known-limitations).

## The instrument

- **Native 48 kHz audio engine.** Synchronous processing works on the current audio block, with adaptive MINIMAL latency or fixed DMA sizes of 8, 16, 32, 64 and 128 frames. An empty, settled direct route avoids optional effect buffering.
- **Modular DSP.** LLFX modules are installed independently of the firmware, with their own controls, code and instance state. Serial chains have up to 16 slot addresses; a two-slot parallel route is also available. Actual capacity is determined by memory and real-time admission, not just the slot count.
- **Dual-core processing.** CPU0 handles the real-time path; appropriate delays, reverbs and convolution tails use CPU1. The experimental NAM layer-split profile also uses both cores. Worker reservations and resource limits apply.
- **Performance presets.** Forty named preset slots, each with four scenes (A/B/C/D), color, shared effect parameters and independent scene bypass masks. Recall presets and scenes directly from the pedal, via MIDI or in Copilot.
- **Tempo and expression.** Preset BPM, external USB MIDI Clock, manual tap and attack-based Auto Tap, straight/triplet/dotted divisions and module-specific retrigger and momentary footswitch behavior.
- **Core services.** Smart Gate, silent chromatic tuner, Master volume, clipping and DMA/CPU diagnostics. Experimental per-preset overclock settings and USB Audio/reamping are available.
- **Browser tools.** Install firmware, back up and restore storage, manage the LLFX library, edit chains and presets, import/export LLP files and use Copilot as a live controller.

[Pedal controls, MIDI, scenes and presets](docs/LLP.md) · [Architecture](docs/COMPUTE-SPEC.md)

## LLFX — an independent effects format

An LLFX file contains native executable DSP and its control descriptors. The firmware loads compatible modules into executable memory and allocates state per instance. The pedal and editor generate controls from module metadata; compatible effects can be updated or replaced without rebuilding the firmware.

The SDK includes native clock, attack and footswitch services, synchronous, asynchronous wet and split-processing profiles, extended control descriptors, and factory/user **micro presets**. A micro preset loads a reusable set of module parameters into an instance; an LLP preset stores the complete sound independently.

The [repository catalog](web/modules/catalog.json) currently lists **93 module packages**, including original COMPUTE designs, circuit-inspired effects and adapted EttoreBox/OpenPocket algorithms. The catalog is the source of truth for available versions. The installer offers an optional 18-module basic kit.

### Selected effects

| Module | Character |
| --- | --- |
| [RITMIK AMP](modules/pedal-effects/ritmik-amp/) | Four algorithmic amplifier channels: Twin-inspired clean, Bassman-inspired breakup, Orange-inspired crunch and SLO-inspired lead. Switchable Stomp tone stack. |
| [KENTAUR](modules/kentaur/) | Circuit-modelled germanium overdrive with parallel signal blending. |
| [AMPERE DISTORTION](modules/pedal-effects/ampere/) / [PERCOLATOR](modules/pedal-effects/percolator/) / [TOMMY](modules/pedal-effects/tommy/) | Original and circuit-inspired drive designs with independent dry blending. |
| [PITSCHMASCHINE](modules/pedal-effects/pitschmaschine/) | Polyphonic or classic monophonic pitch shifting, 16-step sequencing, editable patterns, retrigger and foot-controlled gliss. |
| [GLITSCHMASCHINE](modules/pedal-effects/glitschmaschine/) | Stereo glitch, freeze and stutter with tempo, grain/frame control and live degradation. |
| [NEBELMASCHINE](modules/pedal-effects/nebelmaschine/) | Eight-voice granular effect with pitch spread, freeze and motion. |
| [SCHWARZLOCH](modules/pedal-effects/schwarzloch/) | Modulated stereo Plate, Hall and Blackhole reverb on the wet worker. |
| [STIMMASCHINE](modules/pedal-effects/stimmaschine/) | External-input VS-6-inspired formant modulation with attack-triggered TALK articulation and a tempo/free-running shift LFO. |
| [CAB IR](modules/pedal-effects/cab-ir/) / [CAB OPEN](modules/pedal-effects/cab-open/) | 48 kHz impulse convolution with optional CPU1 long tail, or algorithmic speaker models. |
| [NAM](modules/nam/) | Experimental dual-core A2-Lite capture playback at 48 kHz; hardware admission and CPU1 stability are still under investigation. |

Also available: compressors, EQs, modulation, delay, reverbs, harmonizers, octave effects, organ/synth effects and adapted amplifier models.

**[Full module library](https://alexknip-producer.github.io/compute-blackbox/editor.html#library) · [Compiled packages](web/modules/pedal-effects-v1/) · [Effect sources](modules/) · [Basic kit manifest](web/basic/manifest.json)**

## Get started

1. **Check the hardware layout.** COMPUTE targets the supported AC791N Black Box with a 1 MiB flash layout and application at `0x4000`, as used by LL 964. Factory V22 and later use a different layout and must not be flashed with these packages. Do not assume compatibility from the enclosure alone.
2. Open the [firmware installer](https://alexknip-producer.github.io/compute-blackbox/) in desktop Chrome or Edge, connect one pedal over USB and grant MIDI/SysEx access. Keep USB and power connected throughout installation. Select an appropriate build for your hardware and testing needs.
3. On compatible current firmware, use **Back up modules & user space** before updates or destructive storage operations. **Install basic modules** replaces the installed module collection; leave it unchecked to avoid that replacement. Restore and Clear have explicit confirmations.
4. Open the [editor](https://alexknip-producer.github.io/compute-blackbox/editor.html), connect, and use **LLFX library** to install compatible effects. Add modules to a chain, adjust controls, and save the preset. The pedal can also edit the sound without a computer.
5. For stage control, open [Copilot](https://alexknip-producer.github.io/compute-blackbox/editor.html#copilot) in a Web MIDI-capable browser (including Android Chrome with USB OTG). Switch A–D, navigate saved presets and use the pedal's tuner.

Firmware and LLFX packages are distributed through the repository-backed installer and catalog, not through an assumption that all builds are stable GitHub Releases. Older builds are retained for controlled comparison. Use the exact build ID when reporting a fault.

### Models and impulses

Import compatible local `.nam` / `.namb` captures in the editor or use **Browse TONE3000** from a NAM or CAB IR block. NAM requires the supported 48 kHz A2-Lite architecture; arbitrary NAM models are not supported. CAB IR supports installed impulse resources; Short uses 512 taps and Long can extend the tail to 8192 taps. See the [NAM guide](modules/nam/) and [CAB IR guide](modules/pedal-effects/cab-ir/).

TONE3000 downloads require its account/authorization flow. Imported resources and saved presets can be recalled offline. Powered by [TONE3000](https://www.tone3000.com). [API and integration terms](https://www.tone3000.com/api).

## Hardware and known limitations

- The current default build at the time of this documentation update is `m8-nam-diag-01`, intended to diagnose NAM CPU1 activation failures. Some captures may be rejected with **NAM needs CPU1** even in an otherwise empty preset. Do not treat successful emulator runs as proof of hardware compatibility.
- One active NAM reserves CPU1; Long CAB, wet workers/tails and USB streaming can compete with it. Other effects are subject to executable SRAM, state RAM and callback deadlines. The engine can reject a graph rather than admit an unsafe workload.
- Low latency is a design priority, not a blanket measured ADC-to-DAC figure. Buffer duration is not total analog latency; pitch algorithms and wet-processing profiles have their own delays. Absolute calibrated analog latency and sustained worst-case workloads remain to be qualified.
- Physical USB Audio, clock drift, overclock behavior, recovery and BLE coexistence require the specific validation recorded in the [roadmap](docs/ROADMAP.md) and [bench records](docs/BENCH.md).
- Back up before experiments. Pre-M6 rollback changes the storage layout and erases installed effects. Interrupted updates may need the matching package's Resume procedure; a device in mask-ROM UBOOT needs its board-specific recovery procedure.

## Develop for COMPUTE

COMPUTE includes the firmware, native LLFX SDK, module sources, browser tools, host tests and **COMPUMULATOR** — a two-core pi32v2 emulator for exercising packaged firmware and modules, DI audio processing and deadline diagnostics.

On x86-64 Linux, install Git, Make, a C compiler, Python 3, curl, xz and CA certificates. The setup script verifies the pinned JieLi toolchain archive.

```sh
sh tools/setup-toolchain.sh
make check
```

- `make m8` — build the current M8 firmware target; the matching package and manifest are written under `build/`.
- `make test` — host-only checks.
- `make installer-check` — installer/catalog and simulated update checks (Node 22+).
- `make pedal-effects-test` — build and test the effects collection.
- `make compumulator-test` / `make compumulator-example` — emulator tests and an end-to-end example (Rust required).

An existing toolchain can be selected with `JIELI_TOOLCHAIN=/absolute/path/to/toolchain`. To run the browser tools locally:

```sh
python3 -m http.server 8080 --directory web
```

Open `http://localhost:8080`. For the CLI installer, use `npm ci --prefix tools` followed by `node tools/flash.mjs --dry-run` before an intentional flash. Always use matching package/manifest pairs.

[LLFX SDK and format](sdk/llfx/README.md) · [Extended controls](sdk/llfx/CONTROLS.md) · [Split processing](sdk/llfx/SPL1.md) · [COMPUMULATOR guide](docs/COMPUMULATOR.md) · [DSP profiling](docs/DSP-PROFILE.md)

## Project records and credits

| Document | Purpose |
| --- | --- |
| [Roadmap & current state](docs/ROADMAP.md) | Implemented features, active work and remaining release gates |
| [Presets and controls](docs/LLP.md) | Player-facing controls, editor, MIDI and LLP format |
| [Architecture specification](docs/COMPUTE-SPEC.md) | Design requirements and original milestone plan |
| [Development state](docs/DEVELOPMENT-STATE.md) | Build-specific software results and engineering evidence |
| [Bench](docs/BENCH.md) | Physical observations and test procedures |
| [Handoff](docs/HANDOFF.md) | Current reference build and historical handoffs |

COMPUTE is distributed under [GNU GPL v3](LICENSE). It builds on documented work from Pitschmaschine, EttoreBox, OpenPocket and other upstream projects; third-party components retain their applicable licenses and attributions. See [NOTICE](NOTICE.md) and [LICENSES](LICENSES/) for the full provenance, including vendor inputs.

Independent community firmware. Not an official M-VAVE product.
