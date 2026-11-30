# COMPUTE roadmap

COMPUTE is ready to use as a modular pedal when a guitarist can install an effect, change the sound, save it and recall it after power-up. The first independently distributed effect is KENTAUR in M5. A working USB recording interface, familiar foot controls and the browser installer are part of that product. [Product specification](COMPUTE-SPEC.md)

## Current work

M6 storage has passed software acceptance at 48 kHz / DMA16. The next pedal trial is a USB-free cold start with installed KENTAUR, followed by removal and a second cold start into RAW THRU. [M6 results](DEVELOPMENT-STATE.md#m6-persistent-effects)

M5 used 48 kHz / DMA16 as its default. Matched DMA32 and DMA64 bench builds run the same LLFX module for physical timing comparisons. [DMA diagnostics](DEVELOPMENT-STATE.md#m5-dma-diagnostics) The owner heard clean RAW THRU, checked the gate/bypass comparison and confirmed the tuner works (A2, Faults 0). Carry those results forward. Windows listed the pedal as both an input and an output after the reported m3-core-03 install. The first name shown was Hortator. Removing that entry exposed the COMPUTE BlackBox name. The owner wants the factory Black Box identity for Windows tools.

**M4 serial and parallel routing passed host checks in `m4-route-02`.** Two branches can process the same post-gate block and mix before tuner mute and Master. The firmware sizes the execution list for its active instances. Tests exercised 16 in series and 16 split across both branches. The public build boots with an empty route. Listening and DMA headroom measurements remain open for the combined pedal session. [M4 build and results](DEVELOPMENT-STATE.md#m4-parallel-guitar-routing)

**M5 software acceptance passed in `m5-kentaur-01`.** KENTAUR now replaces the first drive and adds an external MIX control. Software checks cover the native module, three-control migration and complex frequency response. The pedal has metadata-driven PARA controls, per-slot foot bypass and a CPU meter. The combined hardware session covers sound, controls, silent tuning and worst-case DMA16 timing. M6 adds module persistence. [M5 build and results](DEVELOPMENT-STATE.md#kentaur) · [SDK and controls](../sdk/llfx/README.md)

The owner has deferred hands-on testing to a later combined session. Continue with software checks between builds and record pending physical observations as **NOT RUN**.

**Return to USB** when adding USB RETURN as a graph source, or sooner to diagnose an actual USB regression. Physical 48 kHz capture and playback and factory flasher detection on m3-core-04 remain open. Windows discovery of both directions on m3-core-03 is already recorded. The analog graph can proceed independently. Formal M3 exit and its handoff still require owner confirmation. [M3 state](DEVELOPMENT-STATE.md#task-03-core-services) · [USB bench](BENCH.md#windows-audio-discovery)

## Milestone exit criteria

| Milestone | Deliverable |
|---|---|
| M0 · Foundation | A developer can reproduce an installable Black Box firmware package with documented source and licenses. |
| M1 · Direct sound | Plug in and play through RAW THRU. Master adjusts volume smoothly, passes unity at 50% and indicates actual output clipping. |
| M2 · Adaptive latency | Activation chooses a compatible buffer size with measured headroom. Only qualified workloads enter the supported table. Formal exit is OPEN. |
| M3 · Core services | Operate the gate, tune silently with the footswitches and resume playing. Windows exposes both USB audio directions, 48 kHz audio passes both ways and USB-MIDI remains available. |
| M4 · Routing | Hear a live signal through a graph with serial and parallel routes. Two instances can have independent settings and a raw-input analyzer can observe the original guitar. |
| M5 · LLFX runtime and pedal controls | Load a separately built KENTAUR without reflashing firmware. Edit GAIN, TREBLE, LEVEL and MIX with PARA and toggle the selected instance by foot. Publish the ABI and the SDK example used to build the module. |
| M6 · Module storage | Install or remove a module in flash. Installed modules survive restart and an interrupted install preserves the last valid catalog and firmware. |
| M7 · Presets | Save a sound and recall its routing, parameters and MIDI mappings. A missing effect remains identifiable and retains its settings. |
| M8 · Web editor | Install a local or catalog effect, edit its parameters and recall the saved sound from the browser. |
| M9 · BLE and MIDI | Control the pedal over BLE-MIDI while USB Audio runs without interruption or overload. |
| M10 · Effects | Add Chorus, Digital Delay and the raw-input MIDI Tracker. They exercise shared code, independent settings, delay memory and MIDI output. |
| M11 · NAM and IR | Install an A2-Lite model engine and cabinet IR processing as modules. Their inactive states leave Core DSP memory available. |
| M12 · Release | Ship the installer, SDK, supported configurations and known limits. Verify the compatibility, update safety and performance claims made for that release. |

The five clean starts belong to the 44.1 kHz / DMA64 baseline. The three 48 kHz RAW THRU trials and the 2.000 ms relative DMA64-to-DMA16 difference are recorded once in the bench history. Formal M2 qualification and absolute analog latency remain OPEN. Reopen the relevant measurement when a change, observed failure or support claim depends on it. [Physical evidence](BENCH.md#reported-pedal-results-and-deferred-continuity-test)
