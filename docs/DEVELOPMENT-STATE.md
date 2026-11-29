# COMPUTE 0.1.0 development state

Task 01 produced an independent pi32v2 target build and host validation for M0/M1. Nominal configuration is 44,100 Hz, signed 24-bit stereo slots, 64 frames per DMA half. Physical Black Box and RME validation are **NOT RUN**. The release name on the screen is COMPUTE 0.1.0. Its USB device product is COMPUTE BlackBox. BlackBox_970 is the M-UPGRADE protocol identity chosen for this image. The RAM loader retains ota-OpenPocket_900 for installer recognition.

## Hardware and dependency audit

The reference revision is fc2443d3aec6a6c734499fff5af0f26485000a82 on experiment/low-latency. The separate 964 comparison build used this revision and the same pinned JieLi toolchain. [Source tree](https://github.com/alexknip-producer/pitschmaschine/tree/fc2443d3aec6a6c734499fff5af0f26485000a82)

| Reference sources | Finding and COMPUTE decision |
|---|---|
| firmware/px_audio.h, firmware/sdk/iis.bc, docs/AUDIO-SDK.md, docs/STOCK-FIRMWARE.md | External ADC → PA8/DAT1 → ALNK0 RX DMA. Master clocks are PA4/5/6. PA7/DAT0 → external DAC → SGM8905 output amp, enabled by PA9. Two right-aligned 24-bit words per frame. SDK sr_points is 128 words, half size is 512 bytes, both RX and TX rings together occupy 2,048 bytes. sdk/iis.bc was also inspected as LLVM IR. |
| firmware/px_aorder.h, docs/LOW-LATENCY.md | Normally RX completes just before TX. A late combined IRQ runs DAT0 TX first. The reference saves a free TX half and a deadline. COMPUTE pairs RX/TX in either order on CPU0, holding just the address of the first free half. The second event performs the output transfer immediately. It checks CON0 bits 12/13, ADR0/ADR1, length and elapsed TIMER4 ticks. A TX-first orphan is silenced. A stale half is discarded. Faults include repeated half addresses, long RX intervals, late pairs and an IRQ at or above one nominal period. |
| engine/px_dsp.h, engine/px_dsp.c, firmware/px_audio.h | LL 964 extracts left guitar input, scales by 0.5 before input trim, runs the graph/amp/NAM on CPU1 with CPU0 helper work or fallback, collects results and mixes optional USB/Bluetooth. Its master coefficient is (p/100)² and its soft knee bends above 0.8 full scale. COMPUTE links a dedicated stereo integer transfer, Master and final PCM clamp. CPU1 is unused. |
| firmware/openpocket.c, docs/HARDWARE-HANDBOOK.md | Reused the LCD transport, PA10 ADC control, watchdog, stack/write/bus/PC guards and repeated-failed-boot ROM recovery. COMPUTE holds the amp disabled until DMA progresses with silent output, then ramps to the knob level. An observed stream stall after startup mutes the amp and leaves the update interface running. Fault handling retains the crash record. HOME on PA1 or the USB soft key enters ROM recovery. |
| firmware/app.ld, firmware/bt/app-bt.ld, firmware/build.sh | Kept the XIP entry, main RAM, RAMTEXT, stack guards, NOINIT and reserved ROM/vector areas. Preserved the packaged app slot of 0x9D740. Dropped CPU1 mailboxes, effect pools and cache-way repurposing. Link and image checks cover every allocated section, file payload and RAM loader address. |
| firmware/px_usb.h, firmware/px_uaudio.h, docs/USB-AUDIO.md | USB device/SysEx, TIMER5 polling, staging validation and ROM entry serve updates. M1 runs TIMER5 below ALNK0. USB Audio requires stream descriptors, endpoint handling, rings, clock tracking and future independent ASRC. |
| firmware/px_editor.h, firmware/px_midi_io.h, firmware/ble, firmware/bt | Upstream editor frames serialize its static effect/preset types. Musical MIDI routes to the old control engine, BLE requires radio configuration, controller/host stacks, interrupts and RAM. Future Core services must own their ports and state. M1 drains ordinary USB MIDI events to keep update SysEx responsive. No musical routing, editor protocol, A2DP or BLE stack is active. |

## Audio semantics

Both input slots keep their channel and sample order. At settled 50%, each signed 24-bit PCM value is copied exactly, regardless of unused high bits. This includes both PCM rails. The upstream hardware notes identify the guitar on the left and a low-level right input. The M1 routing choice preserves the right slot for measurement. Test the left output contact for guitar THRU. Analog gain, codec group delay and physical channel balance require measurement.

Target gains and displayed dB are table lookups calculated from the specified formula when building. Unity is exactly 1 in Q24. Each change interpolates from the current coefficient over 128 stereo frames, with one coefficient per frame. The ramp introduces no audio FIFO. The widened signed product is compared with both PCM rails before quantization, saturated if needed, otherwise truncated toward zero. At unity the fast path bypasses multiplication. The clip latch uses the actual post-gain sample including any in-progress ramp.

The main loop serializes Master updates, clip clear and status snapshot by briefly disabling interrupts on CPU0. The whole audio callback runs on that same core. An old block cannot publish a late clip after the clear. Rendering uses the snapshot with interrupts enabled. Identical knob settings return without clearing the latch.

## Build and resource evidence

The Linux x86-64 vendor archive is pinned to SHA-256 a1545cddbc451a06bac43eb5cd96d831470c42a97c5c0b1f98879a20fc7647bd. Rebuild with the commands in README.md. The Task 01 revision is identified by the annotated task01-m0-m1 Git tag.

| Linked or generated quantity, bytes | COMPUTE 0.1.0 | Pitschmaschine LL 964 |
|---|---:|---:|
| Unpadded application payload in Flash | 20,436 | 643,928 |
| FWSC including fixed app slot and loader | 676,083 | 676,083 |
| Main RAM occupied through end of BSS, of 98,304 | 10,080 | 95,904 |
| RAMTEXT code | 2,784 | 77,908 |
| RAMTEXT region free, of 90,112 | 87,328 | 232 |
| NOINIT allocation | 396 | 15,576 |
| Dedicated DSP pool / cache RAM allocated by linker | 0 / 0 | 253,444 / 8,016 |

The COMPUTE app has 17,636 bytes of XIP text/constants, 16 bytes of initialized main RAM and 10,064 bytes of BSS. The DMA rings are included in BSS. Fixed stack reservations remain outside the main RAM row. LL 964 additionally allocates 24,036 and 7,596 bytes in its two low-RAM regions. These are linker measurements. Stack high-water, cache stalls, actual clock, worst-case processing time and interrupt headroom on hardware remain open.

| Build output | SHA-256 |
|---|---|
| COMPUTE-0.1.0-BlackBox.fwsc | b422740cc092ecd6314977663f52ac5b3a2b2eeb872eb8337643f465d68ef2b1 |
| COMPUTE-0.1.0.bin | 536052ecc2c29ad1b94c9c9a464d08737974032b4f8b92a2777a31d481d69f6f |
| ota.bin (7,391 bytes, rebuilt and byte-identical to the pinned reference loader) | c28ee7acb6607be567f819750fa7e313a1555e9695cfe4923d508a80a96ca2a8 |
| Independently rebuilt BlackBox_964.fwsc, matching its pinned manifest | 48ba23679abeb5127e5f56aa035c173a75e54d5ffb749a0582ef5c6434d9f7bc |

## Verification

| Command or check | Result |
|---|---|
| make check with target toolchain | PASS. App and RAM loader link, ELF entry, section boundaries, physical load addresses, binary contents, manifest, both UFW CRCs, embedded loader and decrypted app bytes verified. |
| make test | PASS. All 101 settings, signed PCM extrema, exact unity, mute, linear signal transfer through the former knee, boost to the clamp, retarget mid-ramp, both clip signs/channels, persistence on silence and status reads, same-setting retention, clear and relatch. |
| DMA model in tests/audio.c | PASS. 100,000 alternating DMA64 half pairs with mixed callback order, wraparound of the timer, exact sample equality, active-half protection, stale pairs and bad lengths. The current RX appears in the free TX half at the same boundary. |
| GCC host build with AddressSanitizer and UndefinedBehaviorSanitizer | PASS on the audio/DMA suite. |
| node tests/recovery.mjs /path/to/pinned-reference | PASS. Actual FWSC and M-UPGRADE protocol on a simulated 1 MiB NOR, running the imported C updater and loader core. LL 964 → COMPUTE → LL 964. Verified reported identities, app bytes, unchanged boot head and every byte outside the app and staging ranges. |
| python3 tests/test_latency_wav.py with NumPy/SciPy | PASS. Recovered 133-frame onset and 143-frame peak on 11 synthetic impulses at three thresholds. |
| Physical audio, boot, LCD, knob, updater, recovery and RME capture | **NOT RUN**. No Black Box or RME interface was attached. |

At nominal 44.1 kHz one DMA half spans 1.451 ms. In the aligned ping-pong model the matching sample reaches TX after 128 frames, or 2.902 ms. Both M1 and the reference RAW THRU share this model. The analog delay also includes converter filters and RX/TX phase. Use BENCH.md to obtain real measurements. A check of half ownership at callback time cannot prove sufficient remaining time to complete the writes on the physical board.
