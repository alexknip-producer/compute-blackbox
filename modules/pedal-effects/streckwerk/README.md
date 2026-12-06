# STRECKWERK v1.0

STRECKWERK captures a short instrument fragment after an onset and plays it as a digital loop or granular stretch. Capture takes the mono sum at the module's position in the chain. Dry keeps the input stereo and its original timing.

- **Main.** Choose **LOOP** for repeating fragments and **GRAIN** for overlapping grains. **CAPTURE** sets the recording window. **XFADE** sets the length of a loop splice. Zero gives the direct jump to the next loop. **STRETCH** divides the grain scan speed from 1× to 128×. **INF** freezes the scan origin. **JITTER** still scatters grain starts. **SPREAD** chooses how far each new loop or grain can pan.
- **Amplitude.** **ATTACK LVL** controls the instrument until the fragment is ready. **MIX** takes over once playback starts. Set ATTACK LVL to 0 and MIX to 100 for only the captured sound. The **AMP ATTACK** and **AMP RELEASE** ramps shape the wet voice.
- **Pitch.** **ENV ATT** and **ATT TIME** bend the tail from its starting pitch. **ENV REL** is an additional bend from the pitch reached when release begins. **LFO RATE** and **LFO DEPTH** add sine modulation. Both sources change the read speed, with a combined limit of ±24 semitones.
- **Trigger.** **GATE** releases when the input falls quiet. **NEXT TRIG** sustains until a new capture takes over. **RETRIG RATE** can be off, free from 0.5 to 200 Hz, or synced to a division of Master BPM. It restarts the reader while its current amp and pitch envelopes keep running. Set **PEDAL HOLD** to ON to assign the right footswitch. **MOMENTARY** sustains while pressed. **LATCH** toggles the hold on each press. During either hold, full-level stereo dry plays over the captured tail.
- **Tweaks.** **SENS** moves the onset threshold. **CAP OFFSET** waits before recording. **TRIG GAP** groups attacks such as a single strum. **CHANGE FADE** controls the handoff between captures.

The detector follows both channels in eight-frame steps. A fast peak follower and slower reference distinguish attacks from a sustained note. The release detector has its own hysteresis and 12 ms confirmation. A capture that ends early needs at least 5 ms of recorded material. A note that has already gone quiet still gets a brief attack before release. At 48 kHz the detector adds up to one eight-frame quantum to the onset decision, and the wet sound then waits for capture. The audio path adds zero dry frames. The smallest state-change fade is 24 frames, or 0.5 ms.

There are two 200 ms mono PCM16 banks. PCM16 stores the LLFX graph range with three guard bits. The writer fills a free bank incrementally and waits for an in-progress reader handoff before publishing it. Onsets during capture or a bank fade are discarded. Retrig ticks during a fade are also discarded. Each player uses at most two heads, so at most four heads sound during a change of fragment, engine or retrig. GRAIN uses complementary triangular overlap with roughly 50% overlap. Grain length shrinks with available material and current reading speed. Pan uses gains of 1 ± pan, so a stereo fold-down by average preserves the wet amplitude. A fully panned voice can reach +6 dB in one lane.

## Installation and verification

Install `STRECKWERK.llfx` from the Sound Editor library. The module uses the M12 declarative layout and a 32-byte snapshot with stable MIDI coordinates. `m12-sequence-editor-01` is the published firmware used for qualification. The module is synchronous on CPU0.

With the JieLi toolchain configured, run from the repository root:

```sh
make streckwerk-test
sh tools/build.sh m12-sequence-editor
python3 tests/streckwerk_emu.py build/m12-sequence-editor-01/*.fwsc \
  build/modules/pedal-effects/STRECKWERK.llfx /tmp/streckwerk-check
```

The C regression uses sanitizers and checks capture timing, short-note completion and release, pitch modulation, foot events, switches between engines, DMA8/16 partitioning, stereo and instance isolation. The strict qualification loads the actual LLFX into firmware, checks execution, and records the DMA, clock frequency, CPU0 interrupt load and deadline margin. It includes a comparison against stereo RAW THRU, pedal MIDI Learn, stable MIDI CC mapping, scenes, foot gestures and the 200 Hz stress case. The USB editor test writes and recalls the module's 32-byte LLP snapshot and verifies conditional UI controls.

Measured on COMPUMULATOR at 48 kHz and 360 MHz. CPU figures are the total share of CPU0 occupied by the audio interrupt. Parentheses give percentage points above RAW THRU at the same DMA setting. Peak is the longest audio interrupt in the capture.

| Scenario | DMA8 CPU0 | DMA8 peak | DMA16 CPU0 | DMA16 peak |
| --- | ---: | ---: | ---: | ---: |
| RAW THRU | 3.18% | 10.27 µs | 1.82% | 14.69 µs |
| LOOP | 8.76% (+5.58) | 29.02 µs | 6.61% (+4.79) | 39.12 µs |
| GRAIN | 9.27% (+6.09) | 30.45 µs | 7.12% (+5.30) | 42.53 µs |
| LOOP, stress | 11.70% (+8.52) | 24.79 µs | 9.55% (+7.73) | 47.82 µs |
| GRAIN, stress | 12.28% (+9.10) | 25.78 µs | 10.13% (+8.31) | 51.66 µs |
| GRAIN, Sync and live changes | 9.40% (+6.22) | 34.50 µs | 7.33% (+5.51) | 55.37 µs |

Private state is 38,904 bytes (38.0 KiB), including 38,400 bytes of capture memory. Executable text is 7,360 bytes. The installable file is 15,780 bytes. MINIMAL selected DMA8 in the stress run. The same stress scenario passed DMA32/64/128. Minimum DMA8 deadline slack was 122.60 µs. Additional guitar, chord and bass DI passed LOOP and GRAIN at DMA8/16. The LOOP average exceeds the 1–3% goal. Measurements are from software, with physical pedal timing still unmeasured.
