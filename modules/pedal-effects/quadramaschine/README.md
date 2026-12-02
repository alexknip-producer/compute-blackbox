# QUADRAMASCHINE V5

Four independent harmony voices share the mono input at the effect's position
in the chain. DRY passes the original stereo channels. A voice at unison,
zero detune and zero drift takes the direct path. VOL OFF fades the voice out.
Factory settings use MONO and CHROMATIC with Voice A at −3 dB and +7 ST.
Voices B, C and D start at OFF.

## Pitch and controls

- **POLY** aligns two overlapping read heads with the POLY PITCH SOLA search.
  **WINDOW** adjusts the grain length from 18.413 to 44.246 ms. Its default
  is 31.746 ms, the POLY PITCH window at 48 kHz. Upward shifts use a
  ratio-dependent 25-tap low-pass FIR before resampling. Both heads use cubic
  interpolation. Each voice keeps its own phase and feedback history.
- **MONO** starts with SOLA and adapts the window to the period of a reliably
  detected note. The spacing between heads spans whole periods. Low bass
  uses a single-period window with an extra half period on the second head.
- **CHROMATIC INTERVAL** spans −24 to +24 semitones. **DIATONIC INTERVAL**
  spans two octaves in either direction and uses KEY and SCALE. Switching
  modes recalls the independent setting for each voice. Until the first lock,
  diatonic voices use unison plus their detune. Unvoiced input holds the last
  confirmed note. MONO and DIATONIC analyze RAW INPUT automatically.
- **DETUNE** spans ±50 cents per voice. **GLIDE** is the duration of a linear
  pitch-ratio ramp, up to 248 ms. **DRIFT** sets a maximum excursion of up to
  31 cents for each independently smoothed random trajectory. Both start
  their range at OFF.

## Delays and feedback

Each voice and the global LOOP owns an independent PCM16 delay. Pitch,
RAW INPUT tracking, the stereo DRY path and the output mixer run at 48 kHz.

| Free TIME when increasing | Storage rate | Control step |
| --- | ---: | ---: |
| 0–250 ms | 48 kHz | 2 ms |
| Above 250–500 ms | 24 kHz | 5 ms |
| Above 500–1000 ms | 12 kHz | 10 ms |

TIME 0 is direct. When shortening a delay the rate returns to 24 kHz at
490 ms and to 48 kHz at 245 ms. Within a rate, moving TIME crossfades
between taps over 5 ms. On a rate change the old tail fades out over 5 ms.
The line starts a new recording, then fades its return in over 5 ms once
the requested history and the filter support are available. The other four
lines continue independently.

SYNC follows Master BPM with straight, triplet and dotted divisions.
The requested division stays selected above one second and plays at 1000 ms.
The live editor displays **48k**, **24k** or **12k** on each TIME control and
adds **LIMIT** while clamped. Pedal division labels give the tempo threshold.
**1/2D L<180** means that the dotted half note reaches the limit below 180 BPM.

Voice FDBK routes the delayed output to its own pitch shifter. At zero-time
unison it contributes zero. LOOP averages the panned wet stereo sum into
a separate, centered delay with a 250 ms default. Zero LOOP FDBK or zero
LOOP TIME disables the return. The dry path stays outside the loop.

Delay storage has 6 dB of headroom. Above 50% feedback, injection of new
signal decreases as the return increases. The feedback percentage still
sets the repeat-to-repeat gain. Each voice VOL spans OFF and −56 to +6 dB
in 1 dB steps.
The mixer reserves headroom for coherent voices based on gains up to 0 dB,
so individual boosts remain audible. A soft knee protects hot delay writes
and the final mix. WET sits next to DRY and adjusts the voices and LOOP
together after the feedback paths. Both controls span OFF and −60 to 0 dB
in 1 dB steps and default to 0 dB.

## Presets and installation

V5 retains module ID `0x51554144` and uses a 32-byte snapshot with 45
controls (stable schema 4). V4 levels for all four voice VOL controls load
at factory values on first recall because their stored codes changed.
V4 MIDI assignments and other settings carry over. When updating from V3,
PAN also loads at center and learned assignments for A PAN, C PAN and
C VOL need to be learned again. PAN has 15 positions including center.
V1 and V2 layouts have no migration. Use firmware with LLFX MIDI I/O,
starting with m8-midi-router-01. Unload the active instance before updating
the module library to free the state RAM needed for replacement.

## Listening and measurements

The V3 archive contains the DI, three matched single-voice renders and a stereo
four-voice POLY example with cascading feedback and a long LOOP. Each
single-voice WAV removes exactly its programmed predelay so that switching
between files compares the bandwidth at the same instant in the performance.
The archive includes settings, attribution and the recording license.
[Download the five PCM24 WAVs](../../../docs/bench-assets/quadramaschine-v3.zip)

The packaged LLFX impulse peaks occurred exactly 12,000, 24,000 and 48,000
frames after the direct output at 250, 500 and 1000 ms. Native regression
tests also cover non-integer stored-sample times, all four decimation phases,
ring wrap, hysteresis, consecutive edits during a fade and decay at 95%
feedback. With a sustained DC send of 0.02 FS and 95% feedback, edits across
both boundaries produced a maximum sample step of 0.001662 FS.

| Native measurement | 48 kHz line | 24 kHz line | 12 kHz line |
| --- | ---: | ---: | ---: |
| 1 kHz gain, 0.5 FS input | −0.001 dB | +0.035 dB | +0.069 dB |
| Largest output spectral line in stopband sweep¹, relative to input | — | −51.62 dB | −51.62 dB |
| Largest interpolation image of a 3011 Hz carrier | — | −111.37 dBc | −78.03 dBc |
| Matched guitar excerpt RMS | −19.89 dBFS | −19.88 dBFS | −19.87 dBFS |

¹ Input tones from 14.4 or 7.2 kHz respectively to 24 kHz in 137 Hz steps.
Each measurement used the final 48,000 frames after filter settling.
The V3 four-voice listening example peaked at −12.02 dBFS with zero clips.

### DMA8 and memory

Strict COMPUMULATOR used m8-panel-library-01 at 360 MHz. Each guitar run
processed 148,800 frames at 48 kHz with four upward POLY voices (+7/+12/+19/+24
semitones before detune), WINDOW at maximum and all five feedback gains at
95%. The mixed configuration used A/B/C/D/LOOP at 200/300/750/500/1000 ms.
The editor-format USB SysEx replies reported the expected rates and LIMIT
flags during TIME edits and 120 → 80 → 160 BPM changes via MIDI Clock.

| DMA8 run | Peak IRQ | Minimum slack |
| --- | ---: | ---: |
| Four voices, mixed rates | 139.20 µs | 27.46 µs |
| Same graph with live TIME edits | 139.07 µs | 27.60 µs |
| Master BPM changes and SYNC limit | 136.23 µs | 30.43 µs |
| Mixed rates plus NEBELMASCHINE v8 at defaults | 156.99 µs | 9.67 µs |
| All five lines at 12 kHz plus NEBELMASCHINE v8 at defaults | 159.36 µs | 7.30 µs |

All captures completed with zero late blocks and zero DMA gaps. QUADRAMASCHINE
declares **186,116 bytes** of private state and zero fixed transport latency.
The LLFX image occupies **47,410 bytes** in the executable pool. The
two-module chain used **253,752 bytes** of private state. These are
emulator measurements. Physical pedal timing and listening were not measured.

Reproduce these runs from the repository root with the pinned JieLi toolchain
and a fresh output directory.

```sh
make m8 quadramaschine-test m8-test
python3 tests/quadramaschine_compumulator.py build/m8-panel-library-01/*.fwsc /tmp/quad-v5
```

[Earlier POLY PITCH and QUADRAMASCHINE V1/V2 listening comparisons](../../../docs/bench-assets/quadramaschine-v2.zip)
