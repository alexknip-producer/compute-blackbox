# PITSCHMASCHINE

Stereo polyphonic pitch shifter for COMPUTE at 48 kHz. A pair of crossfading delay taps shares one read phase for both channels. The dry path and wet-only unison have zero added sample delay. Shifted voices read up to 1000 frames of recent input. The combined interval and gliss range is −48…+48 semitones.

The factory sound runs PROBLEMATIK over 16 forward steps at the preset's sixteenth-note rate. For the demo, set Master BPM to 125. RATE's first position uses the native division. Its remaining positions cover 0.25…16 Hz. GLIDE spans 0…500 ms.

RETRIG uses the native OFF / ON / TAP selector. ON restarts on a stereo input attack or an accepted tap. The STUTTER detector compares fast and slow envelopes of the dry input and allows 30 ms between attacks. TAP follows accepted taps only. The right pedal's MOMENTARY RETRIG acts independently. Each restart takes effect at its audio frame.

Choose CUSTOM to edit steps, or use **Copy to Custom** in the editor to copy the entire selected factory pattern. STEPS controls playback and the number of visible steps. Changing it preserves all sixteen stored values.
