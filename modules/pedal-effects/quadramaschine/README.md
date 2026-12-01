# QUADRAMASCHINE

Four voices share one mono history of the signal at the effect slot. The
stereo dry path adds no buffering. Each voice has its own pitch heads, delay,
feedback, pan and level. The individual feedback returns through the same
voice's pitch heads. The centered global loop recirculates the wet mix after
pitch shifting and panning. A zero loop time still has a causal one-frame
return. Turning a voice's VOL to OFF releases it after a short gain ramp.

Chromatic pitch works in semitones. Diatonic pitch adds a degree control for
each voice, with the chromatic interval used until a clean note locks. With
TRACKING off, the effective mode is Chromatic. Turning tracking back on
restores the selected mode. Poly Chromatic runs SOLA on chords without a note
detector. Mono uses a splice aligned to the measured period when tracking
locks and uses SOLA while a period is unavailable. The shared YIN detector
only analyzes RAW INPUT. The sound sent through the shifters always comes from
the effect slot.

Free times run from 0 to 250 ms in 2 ms increments. SYNC uses Master BPM
and saves a separate division per voice and for the global loop. The
feedback lines use compact PCM16 history at 48, 12, 3 and 0.75 kHz, selected by
the requested tap distance. Longer echoes progressively lose bandwidth.
This keeps all divisions available, including four whole-note taps and the
global loop at 30 BPM. Time and BPM edits crossfade the old and new taps.
The voice and loop returns are bounded separately.

Requires firmware with 32-byte snapshots and RAW INPUT, such as
m8-snapshot32-02. The 45 descriptors occupy all 256 bits. Chromatic pitch and
diatonic degree each keep their own value. LLP and Micro Presets use the
same stable coordinates. XFADE, GLIDE and RANDOM use 32 positions.
The module reports zero fixed transport latency and uses 173,516 bytes of
private DSP state. The processed signal has additional latency from pitch
heads and any programmed delay. In a host impulse test at XFADE 0 and
TIME 0, unison responded on the same frame and two Poly +7 ST phases
responded after 225 and 228 frames (4.69 and 4.75 ms). The pitch-head delay
varies with their phase, XFADE and alignment.

In strict COMPUMULATOR at 360 MHz on m8-snapshot32-02, four Poly voices with
individual and global feedback peaked at 71.1 µs on DMA8, with 95.5 µs
of slack. Four tracked Mono voices after KENTAUR and RITMIK AMP peaked at
88.9 µs on the bass run, with 77.8 µs of slack. The guitar and bass runs
reported zero late blocks. The host tracker identified the three clean bass
notes A1, D1 and E1. Bass recordings are from [Wavebase](https://github.com/cluesurf/wavebase).
