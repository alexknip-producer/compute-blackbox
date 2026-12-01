# PITSCHMASCHINE

Stereo polyphonic pitch shifter for COMPUTE at 48 kHz. The POLY PITCH SOLA engine aligns overlapping grains by waveform correlation. Both stereo channels share the alignment selected from the louder input channel at the start of each search. The dry path and wet-only unison have zero added sample delay. Shifted voices read up to about 2040 frames of recent input. The combined interval and gliss range is −48…+48 semitones.

The factory sound runs PROBLEMATIK over 16 forward steps at the preset's sixteenth-note rate. For the demo, set Master BPM to 125. RATE's first position uses the native division. Its remaining positions cover 0.25…128 Hz (375 samples per step at maximum). Positions 1–100 retain the v1 rates up to 16 Hz. Positions 101–127 add three more octaves of rate. GLIDE spans 0…500 ms.

RETRIG uses the native OFF / ON / TAP selector. ON restarts on a stereo input attack or an accepted tap. The STUTTER detector compares fast and slow envelopes of the dry input and allows 30 ms between attacks. TAP follows accepted taps only. The right pedal's MOMENTARY RETRIG acts independently. Outside TAP MODE, MOMENTARY, GLISS and MOM RETRIG respond on press. Releasing before 300 ms also advances the preset or live scene. A longer hold ends on release in the current preset and scene. Each restart takes effect at its audio frame.

Choose CUSTOM to edit steps, or use **Copy to Custom** in the editor to copy the entire selected factory pattern. STEPS controls playback and the number of visible steps. Changing it preserves all sixteen stored values.
