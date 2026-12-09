# TNMSCHN EP — experimental
A separate note-free electric-piano experiment using the TNMSCHN spacing:
24 complex bands at 12 kHz, center 80–1140 Hz, about Q=8. Each band is
continuously driven by the guitar. The live phase and a smoothed local
phase derivative supply a damped complex carrier. No note numbers, chord
selection, or fixed-pitch note triggers. The local phase estimate can
still be imperfect with dense chords and non-tonal transients; RING=0
keeps the original band carrier and disables the free ringing contribution.

The tine uses a fundamental, velocity-dependent second and third
harmonics and a short fifth-harmonic bell. Soft local prominence limits
ringing from weak adjacent bands. DECAY adjusts ring amplitude time
constant (frequency-dependent), BARK controls dynamic pickup harmonics,
BELL the transient high partial, RING the after-ring amount, TONE the
output low-pass, TREMOLO the 4.6 Hz mono suitcase-style modulation.
Independent DRY/WET dB faders; stereo dry, mono wet. No sample bank,
FFT, pitch detector or audio delay line. At RING=0 wet response is still
limited by analysis bandwidth and a short multirate pipeline. This is
a timbral experiment, not a Rhodes emulation quality claim.

Six bands are processed per 48 kHz frame, each at 12 kHz; per-band
control updates at 1.5 kHz and initialization are staggered. Coefficients
are generated without static data or relocations. Four declared latency
frames account for the decimation transport; narrow-band response is
frequency dependent. No firmware changes.

Build: `make build/modules/pedal-effects/tnmschn-ep.llfx`.
Test: `python3 tests/tnmschn-ep.py`.
