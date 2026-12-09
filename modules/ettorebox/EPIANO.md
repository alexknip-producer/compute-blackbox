# EPIANO (RHODES)

Port of EttoreBox beta 58 RHODES, by steponme82 and OpenPocket contributors.
Source revision [09a2a57](https://github.com/steponme82/ettorebox/blob/09a2a57a07824149523abf05169043267180dadd/engine/px_dsp.c#L4963).
GPL-3.0-only combination with the LLFX SDK.

- 65 semitone-spaced, two cascaded Q=12 filters per band, C2–E7,
  at 12 kHz, after a 4 kHz low-pass.
- Spectral flux picks; harmonic salience and iterative harmonic masking
  identify up to six notes per onset, with a second look for strums.
- Eight electric-piano FM voices with tine bell, nonlinear pickup,
  two decay stages and 4.6 Hz suitcase tremolo.
- Donor controls DECAY, BARK, BELL, TREMOLO, DRY; neutral defaults 50,
  dry muted. Original -8.8 dB wet trim, stereo dry preserved.
- No additional fixed audio transport buffer. Intentional wet response
  delay is approximately 50 ms plus bounded search work (up to ~10 ms),
  later strum notes around 94 ms plus search. Dry is immediate.
- Port spreads filter work over four samples, energy/log work over 64
  samples, and the note search over bounded per-sample steps. 48 kHz
  timing adjusted from the donor's 44.1 kHz. Analysis init is incremental.
  Full chord recognition and physical DSP timing require listening tests.

Build: `make build/modules/ettorebox/epiano.llfx`.
