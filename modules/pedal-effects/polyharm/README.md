# POLYHARM

POLYHARM ports Pitschmaschine HARMONY to a synchronous 48 kHz LLFX. It keeps the HARMONIZER module ID. An existing two-control setup opens in FIXED with its original interval and mix. [Upstream DSP](https://github.com/alexknip-producer/pitschmaschine/blob/049b8bbcae5870d5dd74d0b66f0f1b72eda1bdb8/engine/px_dsp.c)

INTERVAL and VOICE 2 each select from the original 22 intervals. VOICE 2 also has OFF. LEVEL 1, LEVEL 2 and DRY set the three amplitudes. Equal voice levels reproduce the original common mix, including its two-voice normalization. The default is FIXED, +5TH, one voice at 50 and unity dry.

FIXED shifts the complete input, including chords, with SOLA. The eight scale modes harmonize a detected melody in the selected KEY. Both voices share one YIN detector and one audio history. GLIDE slews a changed scale interval over 0–500 ms. The first note attacks in tune. BASS confirms changes across two estimates and compares fractional-lag residuals on ambiguous fundamentals. The 32-sample YIN differences run one lag per four input frames.

Dry is immediate. The wet delay varies with the read heads and their phase offsets. BASS +8 MS reads the wet taps 384 samples further back in the existing history. Switching between the two bass settings crossfades over 64 frames with the same note latch. FAST and BASS use the original tap positions.

## Measurements

At 48 kHz, steady synthetic guitar notes E2–E6 locked in 21.5–27.2 ms. BASS took 43.5–72.0 ms across B0–G3 with a strong second harmonic. The sweep covered every semitone in both ranges. On an 80 ms/note bass phrase, the detected note matched the fundamental being read by the wet heads 57.3% of the time, weighted by the actual head gains. Another 8 ms brought this to 63.3%. The equivalent FAST test measured 91.6% and 89.9%. These measurements describe the test phrases.

Each instance uses 18,136 bytes of persistent state. The LLFX package is 9,670 bytes. The PI32 model measured the following peak instructions per two-voice call across the test plucks and noise. Physical cycle counts and interrupt headroom depend on the pedal and the active chain.

| Tracking | DMA8 | DMA16 |
| --- | ---: | ---: |
| FIXED | 5,887 | 11,436 |
| FAST | 3,262 | 5,824 |
| BASS | 3,545 | 6,400 |
| BASS +8 MS | 3,525 | 6,364 |

Run `make pitch-test` for packaged PI32 instruction counts, PCM comparisons, tracker checks and the modeled pedal chain. Pass Pitschmaschine's `assets/loops` directory to `python3 tests/polyharm.py` to also exercise the lead, arpeggio and chord DI recordings. [Recording credits](https://github.com/alexknip-producer/pitschmaschine/blob/049b8bbcae5870d5dd74d0b66f0f1b72eda1bdb8/assets/loops/ATTRIBUTION.md)
