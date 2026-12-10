# RING MOD

Synchronous 48 kHz modulation effect. A single carrier at SPREAD=0;
SPREAD is the total interval in semitones (two carriers at +/- half the interval).
MONO sums the two carriers and shares the wet signal; STEREO routes them to
independent left/right inputs. The dry path always retains stereo.
FREQ covers 0.1–4000 Hz. ENV modulates carrier pitch by up to +/-2 octaves,
with a fixed ~3 ms attack and adjustable 10–2000 ms decay (time constant).
LFO depth is up to +/-2 octaves, with optional tempo sync. Modulated carrier
frequency is bounded to 0.02–12000 Hz. Square/saw use a control-rate
PolyBLEP approximation; this is not an oversampled ring modulator.
No audio buffers or algorithmic latency. The second oscillator is skipped
when SPREAD is zero (after a short transition). Profile both DMA slice sizes
before claiming actual hardware admission.
New identity 0x52494e47; do not reinterpret legacy EttoreBox 0x45420302
preset data. The old library entry and source are retired by the successful
publication workflow, not before.
