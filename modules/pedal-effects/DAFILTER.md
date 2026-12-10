# DAFILTER (alpha)

Experimental 16-tap sparse cosine FIR filter. Algorithm reference: Niko Conte, Yah Filter (JSFX, supplied by the user). This implementation uses only the mathematical behavior, not the original code. It is not a verified DigiTech Synth Wah clone.

At 48 kHz, the mono wet response is a sum of the left input at delays i * SPACING, multiplied by cos(2*pi*i*YAH/16) * (1-i/16)^DECAY. SPACING 0..150 samples, DECAY X100 0..1200, YAH X10 0..150, SMOOTH 1..500 ms. ENV X10 0..150 gives up to 15 cycles of movement in either direction, driven by a peak follower with SENS (x1..x32), ATTACK 1..100 ms and RELEASE 10..1000 ms. LEVEL -24..+24 dB is before MIX. Manual Yah disables the envelope and uses unity wet gain. Daft Up/Down are experimental starting points, not documented artist settings.

State: 9508 bytes (2304-float history; maximum 2250-sample FIR span). Zero added buffering latency. No FFT, pitch tracking, feedback, or allocations. Cosine recurrence and envelope updated at 3 kHz; decay taper recalculated only on edits, weights linearly interpolated. Tap spacing edits use a 256-frame crossfade, temporarily doubling the FIR work. Reset invalidates old history in constant time. MIX=0 preserves stereo dry; wet is copied to both channels.

Validation: host/PI32 impulse comparison, block-size independence, envelope response, live edits and reset. Actual hardware timing and sound are still to be verified.
