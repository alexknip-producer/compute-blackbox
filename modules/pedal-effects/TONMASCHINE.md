# TNMSCHN ALPHA

Polyphonic filter-bank waveshaper, based on Pocket Synth's POLY mode by the
Pocket Synth contributors, GPL-3.0-only:
https://github.com/isod89/pocket-synth/blob/e5934968ec6c397958a5b099883f250e8934672f/firmware/apps/synth/sy_engine.c

24 constant-peak bandpasses, adjustable Q (default 7), 80 Hz to 1140 Hz, at 24 kHz.
Each band follows its own envelope, is normalized and waveshaped, and
optionally produces a divided suboctave and rectified octave. No pitch
tracker or note allocation. Dense chords can produce intermodulation and
octave glitches. The lowest filters have inherent attack/group delay;
one frame of declared resampling latency is not an analog latency claim.

The port changes the rate, coefficient generation, block processing,
reciprocal scheduling, independent dry/wet gain and output tone/DC filtering.
The wet signal is mono; the dry path retains stereo. No core changes.
Default WET is -12 dB to leave headroom for the original summation.

FLATTEN (0–100, default 0) reduces the contrast between active filter bands
without fixing the overall input amplitude. Each band's output envelope can
be lifted toward the strongest band by up to 12 dB. The relative and absolute
noise knees avoid lifting very weak filter leakage or silence; gain is smoothed
and updated with the existing staggered reciprocal. This can increase the wet
sum; trim WET if needed. No extra block buffering.

ATTACK and SPREAD (0–2000 ms) add a per-band gain ramp and relative start delay.
ORDER selects low to high, high to low, random, center to edges or edges to center.
Each band triggers on its own envelope onset, with hysteresis; RANDOM chooses a
new delay rank per onset. A 2 ms minimum fade avoids a hard step when only
SPREAD is used. Both controls at zero bypass articulation. There is no
audio delay line, sustained notes may decay before their delayed band opens.

SHIFT (-12 to +12 semitones) moves the analysis envelope across the same
filter bank (2 semitones per band; interpolate at odd offsets). Existing
wave-shaped carriers retain their frequencies. It is spectral-envelope
redistribution, not a pitch shifter or a synthesized-carrier vocoder.
Destination gains are capped at +18 dB and very weak carriers are excluded.
The additional work shares the staggered 3 kHz control ticks; no extra
per-band divide, FFT, or audio buffer. Neutral controls retain v3 sound.

Q (2–20, step 0.5, default 7) controls the bandwidth of all bands. Lower Q
increases overlap; higher Q separates bands more selectively but increases
ringing and response time, especially at low frequencies. Peak gain is kept
constant. A settled Q adds no filter-coefficient arithmetic; changes update
one band per eight half-rate samples, with four sweeps (~32 ms). No audio
buffers or added declared latency. Default Q retains exact v4 host output.

Build:
```sh
python3 tests/tonmaschine.py
sh tools/setup-toolchain.sh
make build/modules/pedal-effects/tonmaschine.llfx
```

Install TNMSCHN ALPHA from Other in the COMPUTE editor's LLFX library. Alpha: pi32 deadline
admission, worst-case CPU load and physical pedal testing still required.
