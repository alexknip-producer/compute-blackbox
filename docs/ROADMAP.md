# COMPUTE roadmap

COMPUTE is ready to use as a modular pedal when a guitarist can install an effect, change the sound, save it and recall it after power-up. The first independently distributed effect is Gain. A working USB recording interface, familiar foot controls and the browser installer are part of that product. [Product specification](COMPUTE-SPEC.md)

## Current work

Develop on the fixed 48 kHz / DMA16 profile. The owner heard clean RAW THRU, checked the gate/bypass comparison and confirmed the tuner works (A2, Faults 0). Carry those results forward. The current candidate is m3-core-03, which exposes separate USB Audio and MIDI functions. Physical Windows discovery on this candidate is NOT RUN. The immediate M3 blocker is **Windows audio discovery**. The installer sees the MIDI device, while Windows shows no pedal audio input or output. The installed build ID for that report is unknown.

1. The developer compares the audio-enabled USB configuration in the pinned Pitschmaschine fork with the actual COMPUTE image and corrects device discovery. The first observable result is an input and an output in Windows Sound. No DAW or instrument is needed for discovery.
2. Once both devices are visible, establish 48 kHz capture and playback across the real USB connection. Verify that MIDI remains available. Credit existing gate and tuner results when reviewing M3 with the owner.
3. After the owner confirms the M3 functional exit, hand off the live routing graph to M4. Physical 44.1 kHz compatibility, calibrated latency, rollback and the full M2 bench have their own qualification records. BLE coexistence belongs to M9. [Current handoff](HANDOFF.md) · [Reported results](DEVELOPMENT-STATE.md#task-03-core-services) · [Qualification procedures](BENCH.md)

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
