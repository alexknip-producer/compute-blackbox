# LLFX pedal effects

The collection includes GLITSCHMASCHINE (firmware `m8-tempo-01` or later), RITMIK AMP (ABI 1.4, firmware `m8-llfx-04` or later), 21 ABI 1.2 effects and CAB (ABI 1.3) for COMPUTE at 48 kHz. Open the [editor library](https://alexknip-producer.github.io/compute-blackbox/editor.html#library), select an effect and choose **Install / update**. For the eight reverbs, use a wet-capable build such as `m6-usb-01` or `m7-presets-02`. [Ready-to-load files and SHA-256 checksums](../../web/modules/pedal-effects-v1/) · [SDK and loader](../../sdk/llfx/README.md)

| Effect | Controls |
|---|---|
| [RITMIK AMP](ritmik-amp/README.md) | Four channels with stock or Stomp tone stacks, gain, bass, mid, treble, presence, volume and input low cut. |
| [GLITSCHMASCHINE](glitschmaschine/README.md) | Momentary, latched or automatic stereo stutter with independent Grain and Frame, preset tempo, destructive repeats and live bitcrushing. |
| CE Chorus | Rate, depth, mix |
| Dimension | Four original modes, mix |
| Phase 90 | Speed, depth |
| Small Stone | Rate, color (feedback), depth |
| Uni-Vibe | Speed, intensity, mix |
| Squash | Sustain, attack, level. A linked stereo detector applies the same gain to both channels. |
| Muff Pro | Sustain, filter, level, parallel mix. The 54.3 Green Russian Muff circuit retains both diode stages, the RAT output filter and 4× oversampling. Mono guitar uses one processing path until the channels diverge. |
| [Triangle Muff](../../web/modules/pedal-effects-v1/triangle-muff.llfx) | Sustain, tone, volume. Triangle Standard fuzz with two silicon feedback clippers and the loaded 100 kΩ bass/treble pot. |
| Reverse Delay | Time (250–1000 ms), feedback, mix. A 24 kHz stereo line reads each window backwards. It uses 192,072 bytes of the shared 248 KiB state arena. |
| Poly Pitch | The pitchmaschine-v44 Whammy controls. SHIFT 0/25/50/75/100 corresponds to −24/−12/0/+12/+24 semitones. MIX blends dry and shifted sound. GLIDE slews the ratio over 3–603 ms. |
| Poly Octave | DRY, OCT −1 and OCT +1 independently mix the original and both shifted voices. |
| [Church Organ](../../web/modules/pedal-effects-v1/church-organ.llfx) | Pipe organ with independent 16′, 8′, 4′ and 2′ stops and DRY. The stops sound at −12, 0, +12 and +24 semitones. The wet path retains the 60 ms attack, 450 ms release and 0.4 Hz celeste. |
| Harmonizer | Ettorebox beta 54 fixed interval and mix, with unity dry. INTVL selects −12, −7, −5, −4, −3, +3, +4, +5, +7 or +12 semitones in order. |
| Room, Hall, Cathedral, Ambient | Each has its own eight-line feedback network tuning, modulation and decay. Controls are decay, tone and mix. |
| Plate | Dattorro cross-coupled plate. Decay, tone and mix. |
| Spring | Dispersive spring tank. Decay, tone, mix and drip. |
| Shimmer | Octave-up feedback. Decay, tone, mix and shimmer. |
| Gated | Gated tail. Hold, tone and mix. |

The synchronous modules process the current 8 or 16 stereo frames and retain per-instance history. The grain shifters share stereo read positions and spread the donor's overlap search across samples. Wet grain delay varies with the read heads and alignment. Poly Pitch declares 765 frames for the fully wet default at unison. Poly Octave and Harmonizer have an immediate dry path.

Each reverb runs a 24 kHz tank on CPU1 with the SDK's smallest worker job (32 full-rate frames). CPU0 passes stereo dry at unity and adds the stereo wet return two jobs later. The port subtracts those 64 frames from available pre-delay. Spring and Plate use the full 1.33 ms transport on their wet signal. The firmware supports one active or ringing wet module at a time. A dropped job invalidates histories without clearing the audio rings in the callback.

## CAB · LLFX ABI 1.3

CAB provides Cabinet, Volume, Low Cut and Long controls. Long defaults to Off. It requires a host with SPL1 and LIR1 support. Run `make cab-test` to build and test the module with all six IRs. [CAB.llfx](../../web/modules/pedal-effects-v1/CAB.llfx) · [Impulse library](../../web/modules/pedal-effects-v1/ir/) · [Firmware handoff](cab/FIRMWARE-HANDOFF.md)

## Build and verify

With the pinned JieLi toolchain installed, run `make pedal-effects-test`. Packages appear under `build/modules/pedal-effects/`. Each JSON manifest and its matching C entry can also be built individually with the SDK.

The tests execute the packaged pi32v2 instructions and compare them with a host build under changing controls. They compare synchronous output and final state at DMA8 and DMA16, check both two-octave pitch extremes on a two-note input, verify that Reverse Delay plays pulses in reverse order, and exercise reverb tails and discontinuity resets. MINIMAL selects the DMA size for the complete graph. Sustained CPU headroom and listening checks require a physical pedal.
