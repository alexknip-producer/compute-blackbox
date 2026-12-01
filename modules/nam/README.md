# NAM — experimental A2-Lite layer split

> **Hardware diagnostic status:** `m8-nam-diag-01` is the current diagnostic package. A physical pedal can reject some captures with **NAM needs CPU1**, including in an empty preset after a cold start. The results below are software/emulator evidence, not proof that every compatible capture runs on hardware. Use the [CPU1 diagnostic procedure](#cpu1-diagnostic-build) to collect the failure rather than bypassing admission checks.

NAM runs mono A2-Lite captures at 48 kHz on COMPUTE firmware m8-nam-01 and later. Install the supplied module through the Amp library, or choose **Add FX → Local LLFX / NAM** and select one to seven `.nam` or `.namb` files together. The library's local install button accepts the same files. In a combined JSON capture the editor selects the 3-channel Lite submodel. A capture must specify 48 kHz, directly or through its container. [Installable NAM with reference capture](../../web/modules/pedal-effects-v1/NAM-DUAL.llfx)

**Model** selects a named capture in the installed bank. **Input Gain** and **Output Level** use COMPUTE's linear gain scale, with 0 for zero gain, 50 for unity and 100 for twice the amplitude. The pedal abbreviates Output Level to “Output Lvl”. Add CAB after NAM when the capture needs a cabinet. Each imported bank gets an ID based on its models, names and order, so installing another bank preserves preset references.

## Layer split

CPU0 runs the input and a prefix of the 23 residual layers. CPU1 finishes the preceding block and the output head. Each layer has one history ring. Two packets hold the input, skip sum and boundary activations. The split starts after layer 12 and moves one layer at a time according to measured suffix time and the cost of the CPU0 audio route. Only a completed suffix releases a layer to CPU0. The return adds 8 samples (0.167 ms) inside NAM. The bypass path has zero additional buffering.

The LLFX 1.4 image uses execution profile 5 and declares its latency in the header. Each entry handles eight stereo frames. The first three parameter bytes hold the model and gains. Bytes 3–6 carry packet index, prefix layer count, suffix flag and history reset. The same Q20 history, Q24 weights and assembly kernels run on both cores. State per instance occupies 89,452 bytes (+216 versus Legacy). The single-model image occupies 17,002 bytes. [EttoreBox v40.5 Layer Split](https://github.com/steponme82/ettorebox/blob/510f765ccc87809f6457d7df11ffeaa6cb87b028/engine/px_nam.c)

One active NAM reserves CPU1. USB MIDI, ordinary synchronous LLFX and short CAB can run with it subject to the route budget. A second active NAM, a wet worker or ringing wet tail, Long CAB and USB audio streaming compete for that reservation. A late worker cannot overwrite the next packet. A missed deadline latches bypass and the foreground reports the failure. Disable and re-enable NAM after correcting the load.

**Existing presets.** Legacy's factory ID and imported bank IDs remain valid. New firmware advertises the dual-core execution capability. Update All never migrates an installed Legacy bank. To migrate a preset, save a copy, add the new NAM, then import the original captures through Local or Browse TONE3000. [Legacy sources and reproducible binary](../../archive/nam-legacy/)

## Verification

Run `make nam-test` for PCM against NAMCore, model changes, both gains and bypass. Run `python3 tests/nam_compare.py build/m8-nam-01/*fwsc` for Legacy/Layer Split at DMA8 and DMA16, 360 and 396 MHz. The latter compares time-aligned codec output for each clean Legacy run. Reports retain the actual clock, route state, IRQ duty, worker samples and late blocks. [COMPUMULATOR](../../docs/COMPUMULATOR.md)

On the 4,608-frame comparison fixture, COMPUMULATOR measured the following percentages of capture time. CPU0 includes the whole audio IRQ. CPU1 is sampled time outside its dispatcher.

| DMA | MHz | Legacy CPU0 | Layer Split CPU0 | Layer Split CPU1 | Late blocks, Legacy / Layer Split |
| --- | --- | --- | --- | --- | --- |
| 8 | 360 | 90.6% | 46.0% | 46.7% | 3 / 0 |
| 8 | 396 | 82.2% | 41.8% | 42.4% | 0 / 0 |
| 16 | 360 | 81.8% | 46.7% | 46.4% | 0 / 0 |
| 16 | 396 | 74.3% | 42.5% | 42.2% | 0 / 0 |

Aligned output matched Legacy sample for sample in its three clean runs. The separate NAMCore reference test measured −92.63 dB error-to-signal ratio. The live-add test starts from an empty MINIMAL preset at 360 MHz, activates the factory model over USB MIDI and checks that DMA8 continues with zero NAM misses after the library read.

On a physical Black Box use an empty preset with Overclock Off. Select MINIMAL, add NAM while audio is running and confirm the actual DMA. Play the same DI with NAM active and bypassed. In CPU Usage record the DSP peak, free time, Run err, NAM C1 (last suffix as a percentage of eight sample periods) and miss count. Repeat at fixed DMA8/16 and with Overclock On after saving and recalling the preset. Switch model, toggle bypass, recall the saved preset and repeat with short CAB. Verify the CPU1 reservation by attempting Long CAB and USB audio in both activation orders. Keep the pedal and its clock setting with each hardware result.

### CPU1 diagnostic build

On `m8-nam-diag-01`, open **Global Settings → CPU usage** and turn PARA. BOOT captures the CPU1 handshake before the audio engine starts. BEFORE and AFTER show the latest NAM route attempt, including its admission result and mailbox request/completion numbers. RUN FAULT and FAULT TIMING retain the last runtime failure until the next fault or reboot. LIVE shows the worker stack high-water mark. EXCEPTION shows the taking core, its PC and SP, and CPU1's EMU status. RETIRE preserves the outstanding mailbox numbers before fallback releases the job.

To compare captures on the Black Box, cold-start with USB disconnected, MINIMAL and Overclock Off. Try the factory and imported models in the same empty preset. For each attempt record BOOT, AFTER and SRAM (image CRC and model index). For a runtime failure also record RUN FAULT, EXCEPTION, RETIRE and FAULT TIMING before restarting. Layer timings use a 24 MHz timer, with 4,000 ticks per eight-frame quantum.
