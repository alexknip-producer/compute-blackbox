# FLANGER

Native COMPUTE modulation effect, independent of MISTRESS and the retired
EttoreBox FLANGER. Mono wet with stereo dry by default; true stereo optional.
48 kHz, two reserved 1024-float rings, linear interpolation, 16-sample LFO
updates with interpolated delay, no CPU1 or additional block latency.
MANUAL 0.1–10 ms sets the minimum delay; DEPTH adds 0–10 ms modulation.
At DEPTH=0 MANUAL controls a fixed comb. FEEDBACK ±100% maps to ±1.10,
with DC protection, one-pole damping and a soft limiting knee; DAMP=0
bypasses the low-pass. POLARITY independently inverts the wet mix.
TRIANGLE, SINE, SAW and INV SAW; stereo phase and independent rate drift.
Reset/mode switch invalidates old ring contents without bulk clearing.
State 8324 bytes, including both delay rings. Actual pedal DMA
admission and sound remain to be tested.
