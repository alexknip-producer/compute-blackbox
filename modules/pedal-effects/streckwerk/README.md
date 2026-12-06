# STRECKWERK

STRECKWERK captures a short instrument fragment on an attack and repeats it as a digital loop or granular stretch. The detector follows both physical RAW INPUT channels before Smart Gate and the effects chain. Capture records the mono sum at the module’s position in the chain. Dry preserves stereo and its original timing.

- **Main.** CAPTURE sets the maximum recording length. With CAP RANDOM at zero every attack uses that length. At 100% each accepted attack draws a uniform duration between 20 ms and CAPTURE. Intermediate settings raise the lower bound. Early note release can still shorten the recording. A playback retrig draws a fresh window within the stored fragment. Each draw uses the original recording length, even after many retrigs. Choose LOOP for repeats with an adjustable XFADE or GRAIN for time stretching from 1× to 128× or INF. SPREAD sets stereo pan variation.
- **Loop overlap.** XFADE starts the next repeat while the previous repeat still plays. At 0% repeats meet edge to edge. At 50% the second repeat enters halfway through the first. At 75% and unison a new repeat enters every quarter-window, with up to four repeats sounding at once. Complementary S-curves soften the join and preserve unity for identical signals. A higher detune can shorten the effective overlap slightly at the top of the range. XFADE also sets the restart fade as a fraction of the retrig interval, bounded by the available audio.
- **Amplitude.** INITIAL ATK sets the level of the live instrument until the fragment is ready. MIX then sets the dry/wet blend. Use INITIAL ATK at zero and MIX at 100% for fully wet output. AMP ATTACK and AMP RELEASE shape the captured voice.
- **Playback.** GRAIN SIZE sets the grain window. DETUNE is an upper bound in cents. Each LOOP repeat and each GRAIN grain draws its own pitch uniformly from unison up to DETUNE, and keeps that pitch throughout its life, including overlaps. Zero gives exact unison.
- **Trigger.** GATE releases when the input falls quiet. NEXT TRIG sustains until a new capture takes over. RETRIG RATE restarts playback at 0.5–200 Hz or a Master BPM division while preserving the amp envelope. Set PEDAL HOLD to ON to assign the right footswitch. MOMENTARY sustains while pressed. LATCH toggles on each press. During either hold, full-level stereo dry plays over the captured tail.
- **Tweaks.** SENS adjusts the input threshold. CHANGE FADE controls the handoff between captures.

The detector measures the raw PCM24 channels in eight-frame steps. A 24 ms peak follower, a 40 ms crest reference and a previous 12 ms window distinguish picks from beating strings. A 70 ms minimum onset spacing groups a strum. The release detector has independent hysteresis and 12 ms confirmation. Capture begins as soon as the onset is detected. A note that ends early needs at least 5 ms of recorded material and gets a brief attack before release. At 48 kHz the detector adds up to one eight-frame quantum to the onset decision, and wet playback waits for the captured fragment. Dry gains no additional frames of latency. Changes between captured fragments use at least 24 frames (0.5 ms) of crossfade.

There are two 200 ms mono PCM16 banks. PCM16 stores the LLFX graph range with three guard bits. The writer fills a free bank incrementally and waits for an in-progress reader handoff before publishing it. Onsets during capture or a bank fade are discarded. Retrig ticks during a fade are also discarded. LOOP uses up to four read heads and GRAIN uses two. Up to eight heads can sound during a transition between two loop players. GRAIN uses complementary triangular overlap with roughly 50% overlap. Grain length shrinks with available material and current reading speed. Pan uses gains of 1 ± pan, so a stereo fold-down by average preserves the wet amplitude. A fully panned voice can reach +6 dB in one lane.

## Installation and verification

Install `STRECKWERK.llfx` from the Sound Editor library. The module uses the M12 declarative layout and a 32-byte snapshot with stable MIDI coordinates. `m12-sequence-live-01` is the published firmware used for qualification. The module is synchronous on CPU0.

With the JieLi toolchain configured, run from the repository root:

```sh
make streckwerk-test
sh tools/build.sh m12-sequence-live
python3 tests/streckwerk_emu.py build/m12-sequence-live-01/*.fwsc \
  build/modules/pedal-effects/STRECKWERK.llfx /tmp/streckwerk-check
```

The C regression uses sanitizers and checks capture timing, short-note completion and release, chord onset grouping, random window bounds, raw-only detection, overlap continuity and per-repeat pitch, foot events, switches between engines, DMA8/16 partitioning, stereo and instance isolation. The strict qualification loads the actual LLFX into firmware, checks execution, and records the DMA, clock frequency, CPU0 interrupt load and deadline margin. It includes a comparison against stereo RAW THRU, pedal MIDI Learn, stable MIDI CC mapping, scenes, foot gestures and the 200 Hz stress case. The USB editor test writes and recalls the module's 32-byte LLP snapshot and verifies conditional UI controls.

The SDK retains the module ID and the stable coordinates of surviving controls. INITIAL ATK inherits ATTACK LVL. Revision 1 LLPs recall with DETUNE and CAP RANDOM at zero.

COMPUMULATOR strict mode at 48 kHz and 360 MHz produced the following total CPU0 audio interrupt measurements. The peak column gives the longest interrupt.

| Scenario | DMA8 average | DMA8 peak | DMA16 average | DMA16 peak |
| --- | ---: | ---: | ---: | ---: |
| RAW THRU | 3.22% | 23.99 µs | 1.85% | 30.92 µs |
| LOOP | 9.67% | 48.63 µs | 7.50% | 78.02 µs |
| LOOP, 75% overlap and 100 ct detune | 12.30% | 54.16 µs | 10.13% | 88.57 µs |
| GRAIN | 9.41% | 50.20 µs | 7.24% | 80.65 µs |
| LOOP, 200 Hz retrig | 11.17% | 44.04 µs | 9.00% | 74.18 µs |
| GRAIN, 200 Hz retrig | 11.88% | 50.16 µs | 9.71% | 83.04 µs |
| GRAIN, Sync and live changes | 9.57% | 45.48 µs | 7.48% | 77.05 µs |

Private state is 38,932 bytes including the two recording banks. Executable text is 6,364 bytes and the package is 12,416 bytes. MINIMAL selected DMA8. Separate guitar, bass and chord DI runs passed DMA8/16. Stress runs also passed DMA32/64/128. Physical pedal timing remains unmeasured.
