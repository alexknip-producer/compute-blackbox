# TNMSCHN COMB (experimental)

Independent fork of TNMSCHN ALPHA v6; existing module and presets are untouched.
Uses the same 24 mono analysis bands (80–1140 Hz), envelope normalization,
waveshaping, sub/octave, flatten, attack and Q. Each shaped band excites its own
fractionally tuned feedback comb at 24 kHz before the band sum. The dry path
is unchanged.

- COMB 0–100: blend, default 70. Zero disables the delay processing after a
  short ramp and invalidates stored history; original ALPHA sound at zero.
- TUNE −12…+12 st: each line is one period of its respective shifted band
  frequency. Changes are staggered and slewed.
- FEEDBACK 0–100: loop gain 0…0.98 (default 85). Partial gain compensation
  reduces the resonance level; at zero feedback the comb is transparent.
- DAMP 0–100: feedback low-pass, default 20 (zero is undamped).
- POLARITY: positive (harmonic peaks) or negative (half-period-offset peaks).
- 22,984 bytes of CPU0 state, including 5,248 float delay samples.
  No CPU1, no new block latency; resonator decay is additional wet history.
  All rings are bounded and stale histories are invalidated without clearing
  large memory blocks in realtime.

The state and CPU cost are experimental; physical pedal DMA admission and sound
must be tested. Install from Other in LLFX Library.
