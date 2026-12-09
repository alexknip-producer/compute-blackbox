# TNMSCHN ALPHA

Polyphonic filter-bank waveshaper, based on Pocket Synth's POLY mode by the
Pocket Synth contributors, GPL-3.0-only:
https://github.com/isod89/pocket-synth/blob/e5934968ec6c397958a5b099883f250e8934672f/firmware/apps/synth/sy_engine.c

24 constant-peak bandpasses, Q=7, 80 Hz to 1140 Hz, at 24 kHz.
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

Build:
```sh
python3 tests/tonmaschine.py
sh tools/setup-toolchain.sh
make build/modules/pedal-effects/tonmaschine.llfx
```

Install TNMSCHN ALPHA from Other in the COMPUTE editor's LLFX library. Alpha: pi32 deadline
admission, worst-case CPU load and physical pedal testing still required.
