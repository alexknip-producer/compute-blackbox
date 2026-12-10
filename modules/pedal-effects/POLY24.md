# POLY24 experimental

24-band cubic waveshaper, derived from TNMSCHN ALPHA (Pocket Synth contributors, GPL-3.0-only). 24 kHz mono bank; 48 kHz common TPT resonant VCF, selectable PRE/POST, stereo dry. DRIVE=60 is multiplier four, symmetric cubic shaping. No hard clip mode, no PWM menu. Q is a numeric slider with half-unit labels. RELEASE tracks stable positive zero crossings within each band's range and continues a decaying normalized oscillator when its envelope falls; this is approximate resynthesis, not independent note voices. DRIFT is a modulated per-band first-order all-pass with phase spread and optional smooth random. Filter LFO supports native tempo sync and S&H. Modulation and release default off. No legacy preset constraints. No audio-buffer allocation.

Alpha: physical audition, CPU admission and worst-case DMA profiling are required. The filter is a TPT SVF/cascade, not a component-accurate Moog model.

## v2: stronger filter envelope

ENV SENS 0 to +36 dB (default +24 dB) scales only the raw input peak detector at its 1.5 kHz control rate. Clamp before attack/decay smoothing and use the clamped target to choose the time constant. ENV AMOUNT +/-100% now corresponds to +/-6 octaves at full envelope. PRE/POST and LFO remain independent. ENV AMOUNT=0% is neutral at all sensitivity settings.

## v3: resonant-loop saturation

From RESONANCE 65 to 100, a smoothstep increases the strength of a bounded cubic damping term in the resonant TPT SVF stage. A linear predictor estimates the damping and the corrected TPT step solves with that nonnegative damping; the second LP24 stage stays linear. This compresses and colors large resonant oscillations rather than clipping the output. Below the threshold the original linear path is unchanged. No extra controls, buffers, or declared latency; high-resonance processing adds one division in the first VCF stage only. The bank Q and DRIVE are unchanged.
