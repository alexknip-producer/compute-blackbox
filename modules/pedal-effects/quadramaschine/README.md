# QUADRAMASCHINE V2

Four independent harmony voices share the mono input at the effect's position
in the chain. DRY passes the original stereo channels. A voice at unison,
zero detune and zero drift takes the direct path. VOL OFF fades the voice out.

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

Each of the four voice delays and the global delay stores PCM16 at 48 kHz.
Free time is 0–250 ms in 2 ms steps. SYNC uses Master BPM with straight,
triplet and dotted divisions. On the pedal and in the editor, **1/8 NA<120**
means that an eighth-note tap is unavailable below 120 BPM. **N/A** marks a
division that exceeds 250 ms throughout the supported BPM range. An unavailable
voice tap fades to silence. The saved subdivision resumes at the exact tempo
when it comes back into range.

Voice FDBK routes the delayed output to the same shifter before its next pass.
At zero-time unison it contributes zero. LOOP averages the panned wet stereo
sum into a separate, centered delay with a 250 ms default. Zero LOOP FDBK,
zero LOOP TIME or an unavailable loop division disables the return and
invalidates its history. Dry stays outside the loop.

Delay storage has 6 dB of headroom. Above 50% feedback, injection of new
signal decreases as the return increases. The feedback percentage still
sets the repeat-to-repeat gain. When the sum of the voice gains on either
channel exceeds unity, the mixer trims all voices equally. A soft knee
protects hot delay writes and the final dry/wet mix.

## Presets and installation

The module retains ID `0x51554144`, all 45 control indices and all 256
stable snapshot bits. The old TRACKING coordinate remains reserved and hidden.
V1 LLP and user Micro Preset values recall in V2. A V1 subdivision longer
than 250 ms follows the availability rule above. Firmware must support
32-byte snapshots and RAW INPUT, as in m8-snapshot32-02 or later.

When upgrading an active V1 instance, save the preset and switch to a preset
without QUADRAMASCHINE before updating the library. Atomic replacement needs
RAM for both states. The host test exercised the real V1 package, the V2
update with the slot unloaded, and recall of both the saved LLP and Micro
Preset. Bypass keeps the instance allocated.

## Listening and measurements

The archive contains aligned DI, POLY PITCH, V1 and V2 WAVs, two four-voice
examples, and separate individual/global feedback examples. The first four
files contain a lead at +12 ST, chords at −12 ST and electric bass E1 at
+12 ST. The published POLY PITCH v4 binary reproduced the reference render
sample for sample. The archive includes input credits and settings.
[Download the eight PCM24 WAVs](../../../docs/bench-assets/quadramaschine-v2.zip)

| Host DSP measurement at 48 kHz | Result |
| --- | --- |
| 10 kHz sine, +24 ST, input peak −12.04 dBFS | Fold near 8 kHz. Output RMS V1 −15.99, POLY PITCH −16.32, V2 −71.67 dBFS |
| 1 kHz sine, same settings | V2 4 kHz output RMS −15.06 dBFS |
| Window comparison on the three DI excerpts | Mean absolute STFT magnitude difference vs POLY PITCH, 1,024-sample Hann, 50% overlap, reference bins above −65 dB. Positions 0 / 8 / 16 / 24 / 31 gave 4.04 / 3.48 / **1.22** / 3.48 / 3.45 dB |
| V2 vs reference output RMS, equal input gain | Within 0.19 dB on each excerpt |
| Wet impulse after 4,096 frames of preroll, default window, TIME 0 | Unison 0 frames, +12 ST 239 frames (4.98 ms), −12 ST 1,076 frames (22.42 ms). First response above 16 PCM24 counts depends on head phase |
| 250 ms delay, 11,987 Hz sine at −18 dBFS peak | PCM16 error RMS −89.07 dBFS |
| Four voices, full-level gains, both returns at 95%, sustained 0.98-FS input followed by silence | Zero clipped output samples |
| 220 Hz tone, +12 ST, 200 ms delay, 60% feedback | Individual repeats near 440, 880 and 1,760 Hz. Global repeats stay near 440 Hz |

Strict COMPUMULATOR used m8-preset-00-02, 360 MHz, 48 kHz and 16,384 DI
frames per scenario. The LLFX declares zero fixed transport latency and
uses **186,516 bytes** of private state. A 350 ms limit would need another
48,000 bytes for the five lines.

| DMA8 scenario | IRQ peak | Minimum slack |
| --- | ---: | ---: |
| Four POLY voices and both feedback paths | 62.42 µs | 104.24 µs |
| Four upward voices with detune, drift and both feedback paths | 105.85 µs | 60.82 µs |
| Four upward voices, maximum window and MIDI sweep to +24 ST | 116.47 µs | 50.18 µs |
| Four MONO diatonic voices on bass after KENTAUR and RITMIK AMP | 118.75 µs | 47.91 µs |
| QUADRAMASCHINE with NEBELMASCHINE, 253,068 bytes of combined state | 80.77 µs | 85.88 µs |

All five captures completed with zero late blocks. MINIMAL also stayed at
DMA8 during the +24 ST sweep. On m8-midi-router-01 the sweep again stayed
at DMA8 with 50.91 µs slack. The four-voice diatonic bass chain had 45.94 µs
slack and the NEBELMASCHINE chain had 85.90 µs. All three captures completed
with zero late blocks. These timings describe the strict emulator.
Physical-pedal timing and a listening assessment on hardware remain unmeasured.
