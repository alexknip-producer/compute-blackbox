# DAFILTER

A 48 kHz dynamic synth wah based on a 16-tap sparse cosine FIR. The algorithm reference is Niko Conte's Yah Filter (JSFX). The wet path uses the left input and feeds both outputs. MIX blends it with the original stereo dry signal.

## Playing the filter

A new instance starts on **Synth Wah**. Picking harder moves the principal wet peak up through the guitar midrange. SENS controls how much movement a quiet note produces. ATTACK and RELEASE follow picking dynamics, and SMOOTH controls how closely the filter follows the envelope. Manual Yah keeps its original eleven settings. With ENV at zero, YAH sets its position directly.

Measured principal wet peak in Hz, using constant peak levels and settled envelopes. These are the lowest-frequency copies of the strongest peak. The sparse response repeats every 48000/SPACING Hz.

| Factory micro preset | −40 dBFS | −30 dBFS | −20 dBFS | −10 dBFS | 0 dBFS |
|---|---:|---:|---:|---:|---:|
| Synth Wah | 507 | 880 | 1467 | 1980 | 2240 |
| Bass Drop | 869 | 754 | 540 | 309 | 171 |
| Glass Pluck | 1116 | 1488 | 2256 | 3288 | 4044 |
| Foldback | 1255 | 1615 | 2013 | 1304 | 851 |
| Slow Bloom | 394 | 643 | 986 | 1247 | 1371 |
| Manual Yah | 77 | 77 | 77 | 77 | 77 |

Each tap at delay `i × SPACING` has weight `cos(2π × i × YAH / 16) × (1 − i/16)^DECAY`. The two X10 controls and DECAY X100 use tenths and hundredths respectively. SPACING sets the frequency scale. At DECAY 1.3 and YAH 3.8, spacing 5, 9 and 21 places the first peak near 2282, 1268 and 543 Hz. DECAY controls its width. With spacing 9 and YAH 3.8, increasing DECAY from 0.6 to 1.3 to 3.4 broadens the −3 dB bandwidth from 316 to 374 to 577 Hz.

## Detector and levels

The detector takes the maximum absolute left-input sample in each 16-frame interval. For a peak `x` from zero to full scale and sensitivity `s = 2^(SENS/20)`, its target is `s × x / (1 + (s − 1) × x)`. This gives quiet notes a useful sweep and retains sensitivity to changes all the way to full scale. At the factory setting the filter crosses its midpoint 5 ms after a level step from −40 to 0 dBFS, and 76 ms after the reverse step.

The sum of absolute wet tap weights is 0.98. This bounds the peak at any filter position and during coefficient interpolation or a spacing crossfade. LEVEL applies to wet before MIX. All factory patches use 0 dB LEVEL. User boosts up to +24 dB use the host's internal headroom. MIX 0 passes stereo dry at unity. On the guitar, chord and bass excerpts used for calibration, factory patches differed by at most 2 dB RMS on each excerpt.

## Implementation and compatibility

Version 2 retains the module ID, parameter order, ranges, packing and zero added buffering latency. Saved settings recall their original values with the revised detector and wet gain calibration. State is 9288 bytes including the 2251-float history, exactly enough for the longest tap. Filter weights interpolate at audio rate between 3 kHz control updates. Moving coefficients advance in the convolution loop. A static position skips the coefficient ramp. Gain and mix smoothing stop when both controls settle. Spacing edits crossfade over 256 frames, and reset invalidates the history in constant time.

Run `python3 tests/dafilter.py build/modules/pedal-effects/dafilter.llfx` with the PI32 toolchain configured. The suite measures individual taps and spectral trajectories, detector timing, peak bounds and DMA8/16 invariance on both the host DSP and the packaged PI32 code.
