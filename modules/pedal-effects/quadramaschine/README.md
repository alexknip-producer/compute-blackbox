# QUADRAMASCHINE V7

Four independent pitch delays share the mono input at this effect's position
in the chain. DRY passes the original stereo channels. Each voice returns
only to its own pitch shifter. The factory preset uses MONO, CHROMATIC and
Voice A at −3 dB and +7 ST, and Voice B at −6 dB and +12 ST.
C and D start at OFF.

## Controls

| Control | Behavior |
| --- | --- |
| ALGO | POLY uses the 31.746 ms POLY PITCH window and SOLA. MONO adapts the window and head spacing to the detected period. |
| MODE | CHROMATIC stores a semitone interval. DIATONIC stores a scale degree and exposes KEY and SCALE. Both use the INTERVAL control. |
| DRY | Stereo input level, OFF or −60 through 0 dB. |
| SYNC | Master BPM with straight, dotted and triplet divisions. A division longer than one second plays at 1000 ms and displays LIMIT in the live editor. |
| VOL | Per voice, OFF or −56 through +6 dB in 1 dB steps. |
| INTERVAL, DETUNE | Two octaves in either direction and an independent ±50 cent adjustment. Live pitch changes glide over 24 ms. |
| TIME | Direct at zero. Up to 250 ms in 2 ms steps, then to 500 ms in 5 ms steps and to 1000 ms in 10 ms steps. |
| FDBK, PAN | Up to 95% cascading feedback. The pan control positions each voice and its repeats together. |

Tracking reads RAW INPUT in MONO and DIATONIC. It holds the last confirmed note
during releases. POLY CHROMATIC skips the detector. Unison with zero detune
bypasses both grain heads and the pitch FIR after the transition. Clean
downward shifts use shared input history. Upward shifts retain the 25-tap
anti-alias filter. Filtered signals and feedback use per-voice history.

Each voice owns a PCM16 line with automatic 48/24/12 kHz storage. When TIME
decreases, the rates switch back at 490 and 245 ms. Within a rate, TIME edits
crossfade taps over 5 ms. A rate change fades out the old history and fades in
the new return after enough samples arrive. At zero time the line skips PCM
writes and reads. Zero-time unison also suppresses the feedback return.

The mixer reserves headroom for coherent voices while preserving boosts above
0 dB. New input injection decreases above 50% feedback. A soft knee protects
delay storage and final output peaks. V6 uses module ID 0x51554144 and a
32-byte snapshot with 38 descriptor fields. The pedal and editor use the same
visibility metadata. V6 has no preset migration.

## DMA8 measurements

Strict COMPUMULATOR at 360 MHz, 48 kHz. The reported POLY CHROMATIC
configuration has A at +7 ST and B/C/D at unison, with voice delays of
410/162/305/0 ms. V5 also has the 590 ms global return at 76%.
Measurements use the same 72,000 input frames. Mean load is the fraction
of capture time spent in the audio IRQ. Peak is the longest single IRQ.

| Configuration | V5 mean / peak | V6 mean / peak |
| --- | ---: | ---: |
| Reported configuration on recall | 46.75% / 92.82 µs | 33.68% / 64.81 µs |
| Same configuration reached by editing B TIME across both thresholds | 46.85% / 92.96 µs | 33.78% / 65.00 µs |
| With COMPUTRESSOR and four scene changes | 48.78% / 98.00 µs | 35.72% / 76.47 µs |

Private state decreased from 186,116 to 161,452 bytes and the LLFX image from
47,410 to 42,204 bytes. Both versions ran at DMA8 with zero late blocks in
these comparisons. V6 also passed DMA16/32/64/128 and selected DMA8 in
Minimal mode. Four upward POLY voices with 95% individual feedback peaked at
122.82 µs on DMA8. With NEBELMASCHINE and all lines at 12 kHz the peak was
143.23 µs. Impulse peaks landed at 12,000, 24,000 and 48,000 frames.

### Audio recovery

The M8 startup diagnostic reports DMA pair timeout when an unmatched callback
expires during the muted startup check. The original Flash activation path
stopped I2S and reopened the previous graph before adding the requested
module. In two live COMPUTRESSOR removals and re-additions the old build
acknowledged all commands but lost 79 DMA frames. The original hardware
timeout and stuck bypass did not reproduce. These tests found sufficient
CPU and SRAM for the reported chain.

The m8-dma-recover-01 build parks the serializer on silent banks while reading
a module from the library. Repeating the same commands produced four success
acknowledgements, zero DMA gaps and zero late blocks. Six masked DMA completions
fell inside the two muted Flash reads. The stream watchdog now schedules a
muted restart at the original DMA size after a stall. A host driver test
forced the RX/TX separation to half a block during recovery and verified
that the next healthy epoch resumed without rebooting.

Actual callback timing, analog muting and listening still require the pedal.
Reproduce the packaged DSP and editor-protocol tests from the repository root
with the pinned JieLi toolchain and a fresh output directory.

```sh
make m8 quadramaschine-test m8-test
python3 tests/quadramaschine_compumulator.py build/m8-dma-recover-01/*.fwsc /tmp/quad-v6
```
