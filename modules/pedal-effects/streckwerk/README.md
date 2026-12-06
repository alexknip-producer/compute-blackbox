# STRECKWERK

STRECKWERK captures a short instrument fragment on an attack and repeats it as a digital loop or granular stretch. The detector follows both physical RAW INPUT channels before Smart Gate and the effects chain. Capture records the mono sum at the module’s position in the chain. Dry preserves stereo and its original timing.

- **Main.** CAPTURE sets the maximum recording length. Early note release can shorten the recording. WINDOW RAND varies playback on every new grain or loop repeat, even during a held note with RETRIG RATE off. At zero each window uses its full effective length. At 100% each window draws between 80% and 100% of that length, with a 32 ms floor. A deliberately shorter window keeps its chosen length. For example, a 154 ms window at unison varies between about 123 and 154 ms. Choose LOOP for repeats with an adjustable XFADE or GRAIN for time stretching from 1× to 128× or INF. SPREAD sets stereo pan variation.
- **Loop overlap.** XFADE starts the next repeat while the previous repeat still plays. At 0% repeats meet edge to edge. At 50% the second repeat enters halfway through the first. At 75% and unison a new repeat enters every quarter-window, with up to four repeats sounding at once. Complementary S-curves soften the join and preserve unity for identical signals. A higher detune can shorten the effective overlap slightly at the top of the range. XFADE also sets the restart fade as a fraction of the retrig interval, bounded by the available audio.
- **Amplitude.** INITIAL ATK sets the level of the live instrument until the fragment is ready. MIX then sets the dry/wet blend. Use INITIAL ATK at zero and MIX at 100% for fully wet output. AMP ATTACK and AMP RELEASE shape the captured voice.
- **Playback.** GRAIN SIZE sets the grain window. DETUNE is an upper bound in cents. Each LOOP repeat and each GRAIN grain draws its own pitch uniformly from unison up to DETUNE, and keeps that pitch throughout its life, including overlaps. Zero gives exact unison.
- **Trigger.** GATE releases when the input falls quiet. NEXT TRIG sustains until a new capture takes over. RETRIG RATE restarts playback at 0.5–200 Hz or a Master BPM division while preserving the amp envelope. Set PEDAL HOLD to ON to assign the right footswitch. MOMENTARY sustains while pressed. LATCH toggles on each press. During either hold, full-level stereo dry plays over the captured tail.
- **Tweaks.** SENS adjusts the input threshold. MAX POLY defaults to 1, with CHANGE FADE setting the crossfade between captures (0–100 ms). Choose 2 for pads. Each new capture enters with AMP ATTACK while its predecessor plays out its own AMP RELEASE. With GATE, a note already releasing continues from its current level. With NEXT TRIG, release starts when the next captured sound enters. Both voices sum at their envelope levels.

The detector measures the raw PCM24 channels in eight-frame steps. A 24 ms peak follower, a 40 ms crest reference and a previous 12 ms window distinguish picks from beating strings. A 70 ms minimum onset spacing groups a strum. The release detector has independent hysteresis and 12 ms confirmation. Capture begins on detection when a bank is free. If both voices are sounding, the next attack fades out the oldest voice in up to 2 ms before reusing its bank. A note that ends early needs at least 5 ms of recorded material and gets a brief attack before release. At 48 kHz the detector adds up to one eight-frame quantum to the onset decision, and wet playback waits for the captured fragment. Dry gains no additional frames of latency. Single-voice handoffs use at least 24 frames (0.5 ms) of crossfade.

There are two 200 ms mono PCM16 banks. PCM16 stores the LLFX graph range with three guard bits. The writer fills a free bank incrementally and waits for an in-progress reader handoff before publishing it. Onsets during capture or a bank fade are discarded. Retrig ticks during a fade are also discarded. LOOP uses up to four read heads and GRAIN uses two. Two LOOP players can use at most eight heads, including sample changes and retrig. A releasing voice keeps its playback position when the current note retriggers. GRAIN reads one head through the body of each grain, then crossfades for up to 2 ms (at most one fifth of the window). This limits cancellation between grains that start at different phases. A separate 1 ms crossfade smooths reads that cross the end of the captured fragment. Grain length shrinks with available material and current reading speed. Pan uses gains of 1 ± pan, so a stereo fold-down by average preserves the wet amplitude. A fully panned voice can reach +6 dB in one lane.

## Installation and verification

Install `STRECKWERK.llfx` from the Sound Editor library. The module uses the M12 declarative layout and a 32-byte snapshot with stable MIDI coordinates. `m12-sequence-live-01` is the published firmware used for qualification. The module is synchronous on CPU0.

With the JieLi toolchain configured, run from the repository root:

```sh
make streckwerk-test
sh tools/build.sh m12-sequence-live
python3 tests/streckwerk_emu.py build/m12-sequence-live-01/*.fwsc \
  build/modules/pedal-effects/STRECKWERK.llfx /tmp/streckwerk-check
```

The C regression uses sanitizers and checks capture timing, short-note completion and release, chord onset grouping, random window bounds, raw-only detection, overlap continuity and per-repeat pitch, foot events, switches between engines, DMA8/16 partitioning, stereo and instance isolation. A sustained-tone regression checks the spread in 20 ms RMS readings with one capture and zero detune, using both 35 ms and capture-limited 177 ms grains. A six-string chord checks retained energy while preserving its natural beating. The strict qualification loads the actual LLFX into firmware, checks execution, and records the DMA, clock frequency, CPU0 interrupt load and deadline margin. It includes a comparison against stereo RAW THRU, pedal MIDI Learn, stable MIDI CC mapping, scenes, foot gestures and the 200 Hz stress case. The USB editor test writes and recalls the module's 32-byte LLP snapshot and verifies conditional UI controls.

The SDK retains the module ID and the stable coordinates of surviving controls. INITIAL ATK inherits ATTACK LVL. WINDOW RAND inherits the former CAP RANDOM coordinate. Existing LLPs recall with MAX POLY at 1. Revision 1 LLPs recall with DETUNE and WINDOW RAND at zero.

COMPUMULATOR strict mode at 48 kHz and 360 MHz produced the following total CPU0 audio interrupt measurements. The peak column gives the longest interrupt.

| Scenario | DMA8 average | DMA8 peak | DMA16 average | DMA16 peak |
| --- | ---: | ---: | ---: | ---: |
| RAW THRU | 3.22% | 23.99 µs | 1.85% | 30.92 µs |
| LOOP | 10.05% | 46.64 µs | 7.87% | 61.54 µs |
| LOOP, 75% overlap with detune and window variation | 12.53% | 48.52 µs | 10.36% | 69.03 µs |
| GRAIN | 9.24% | 39.19 µs | 7.06% | 62.88 µs |
| GRAIN, 154 ms capture with detune and window variation | 9.36% | 45.33 µs | 7.18% | 55.90 µs |
| LOOP, 200 Hz retrig | 11.50% | 46.06 µs | 9.32% | 56.18 µs |
| GRAIN, 200 Hz retrig | 11.56% | 50.18 µs | 9.38% | 64.13 µs |
| GRAIN, Sync and live changes | 9.73% | 45.24 µs | 7.64% | 63.84 µs |
| LOOP pad sequence, one voice | 13.60% | 50.39 µs | 11.41% | 66.01 µs |
| LOOP pad sequence, two voices | 16.22% | 59.61 µs | 14.04% | 84.44 µs |
| GRAIN pad sequence, one voice | 8.63% | 39.19 µs | 6.45% | 51.62 µs |
| GRAIN pad sequence, two voices | 11.38% | 49.04 µs | 9.20% | 63.31 µs |

Private state is 38,972 bytes including the two recording banks. Executable text is 7,364 bytes and the package is 13,480 bytes. MINIMAL selected DMA8. Separate guitar, bass and chord DI runs passed DMA8/16. Stress runs also passed DMA32/64/128. Physical pedal timing remains unmeasured.
