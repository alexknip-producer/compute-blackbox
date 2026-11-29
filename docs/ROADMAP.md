# COMPUTE roadmap

COMPUTE is ready to use as a modular pedal when a guitarist can install an effect, change the sound, save it and recall it after power-up. The first independently distributed effect is Gain. A working USB recording interface, familiar foot controls and the browser installer are part of that product. [Product specification](COMPUTE-SPEC.md)

## Current work

Develop on the fixed 48 kHz / DMA16 profile. The owner heard clean RAW THRU, checked the gate/bypass comparison and confirmed the tuner works (A2, Faults 0). Carry those results forward. Windows listed the pedal as both an input and an output after the reported m3-core-03 install. The first name shown was Hortator. Removing that entry exposed the COMPUTE BlackBox name. The owner wants the factory Black Box identity for Windows tools.

**Next development step — the first M4 guitar route.** Start from the current development branch at 48 kHz / DMA16. Blend RAW INPUT and POST_GATE with the PARA encoder and feed the result into the existing output stage. Verify the mix on the host: the dry end returns the raw samples, the wet end returns the gated samples, and identical inputs keep their level at every setting. Keep the tuner tap on RAW INPUT and its mute downstream of the mix. Prepare the route outside the audio callback and keep direct bypass available. Reuse the existing Master settings and regression coverage.

The owner will try the integrated build in one later pedal session. Continue development with software checks between builds. Carry outstanding physical checks forward as **NOT RUN** and keep the earlier listening results.

**Return to USB** when adding USB RETURN as a graph source, or sooner to diagnose an actual USB regression. Physical 48 kHz capture and playback and factory flasher detection on m3-core-04 remain open. Windows discovery of both directions on m3-core-03 is already recorded. The analog graph can proceed independently. Formal M3 exit and its handoff still require owner confirmation. [M3 state](DEVELOPMENT-STATE.md#task-03-core-services) · [USB bench](BENCH.md#windows-audio-discovery)

## Milestone exit criteria

| Milestone | Deliverable |
|---|---|
| M0 · Foundation | A developer can reproduce an installable Black Box firmware package with documented source and licenses. |
| M1 · Direct sound | Plug in and play through RAW THRU. Master adjusts volume smoothly, passes unity at 50% and indicates actual output clipping. |
| M2 · Adaptive latency | Activation chooses a compatible buffer size with measured headroom. Only qualified workloads enter the supported table. Formal exit is OPEN. |
| M3 · Core services | Operate the gate, tune silently with the footswitches and resume playing. Windows exposes both USB audio directions, 48 kHz audio passes both ways and USB-MIDI remains available. |
| M4 · Routing | Hear a live signal through a graph with serial and parallel routes. Two instances can have independent settings and a raw-input analyzer can observe the original guitar. |
| M5 · LLFX runtime | Load a separately built Gain module, adjust it and hear the change without reflashing firmware. Publish the ABI and SDK example used to build it. |
| M6 · Module storage | Install or remove a module in flash. Installed modules survive restart and an interrupted install preserves the last valid catalog and firmware. |
| M7 · Presets | Save a sound and recall its routing, parameters and MIDI mappings. A missing effect remains identifiable and retains its settings. |
| M8 · Web editor | Install a local or catalog effect, edit its parameters and recall the saved sound from the browser. |
| M9 · BLE and MIDI | Control the pedal over BLE-MIDI while USB Audio runs without interruption or overload. |
| M10 · Effects | Play the planned Klon, Chorus and Digital Delay modules and use the MIDI Tracker. They exercise shared code, independent settings, delay memory and MIDI output. |
| M11 · NAM and IR | Install an A2-Lite model engine and cabinet IR processing as modules. Their inactive states leave Core DSP memory available. |
| M12 · Release | Ship the installer, SDK, supported configurations and known limits. Verify the compatibility, update safety and performance claims made for that release. |

The five clean starts belong to the 44.1 kHz / DMA64 baseline. The three 48 kHz RAW THRU trials and the 2.000 ms relative DMA64-to-DMA16 difference are recorded once in the bench history. Formal M2 qualification and absolute analog latency remain OPEN. Reopen the relevant measurement when a change, observed failure or support claim depends on it. [Physical evidence](BENCH.md#reported-pedal-results-and-deferred-continuity-test)
