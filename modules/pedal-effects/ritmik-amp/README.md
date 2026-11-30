# RITMIK AMP

Four guitar amp voicings in one synchronous stereo LLFX. On a 48 kHz COMPUTE build, select the package under **Use a local .llfx file**, then **Load effect to RAM** or **Install effect to pedal**. [RITMIK-AMP.llfx, version 1](../../../web/modules/pedal-effects-v1/ritmik-amp.llfx)

The pedal exposes eight numeric parameters. MODE pairs each channel with its Stomp setting, so one encoder detent toggles Stomp within a pair.

| Channel | Voicing reference | MODE, stock | MODE, Stomp |
|---|---|---:|---:|
| CLEAN | Fender Twin Reverb, black-panel | 0 | 1 |
| BREAKUP | Fender Bassman 5F6-A | 2 | 3 |
| CRUNCH | Orange Rockerverb, dirty channel | 4 | 5 |
| LEAD | Peavey 5150, lead channel | 6 | 7 |

GAIN sets preamp drive. BASS, MID and TREBLE control the channel’s passive three-capacitor stack. Stomp replaces it at the same point in the signal path with an active Baxandall circuit and a 750 Hz mid bell. Its three controls are flat at 50. PRESENCE adjusts the upper range entering power-stage saturation. VOLUME follows the power stage. LOW CUT sets the input high-pass corner in Hz, from 20 to 250.

Each stereo lane has independent filter, clipping and supply-sag history. The channels share one piecewise-linear saturation table and its integral. First-order antiderivative antialiasing (ADAA) is applied at the input gain stage, followed by biased gain stages, interstage coupling, bandwidth limiting and a sagging power section. CLEAN places the tone stack before the recovery stage. BREAKUP, CRUNCH and LEAD place it after the preamp.

The module runs at native 48 kHz on CPU0, in place. The current input contributes to the current output frame. The ADAA stage averages the transfer function over two successive input values and has fractional small-signal group delay. There is no queued audio block, oversampling, cabinet, IR or NAM processing. Channel changes fade out and back in over 64 frames each way. No second amp instance runs during a switch.

## Build and verification

Use the pinned JieLi toolchain and run `make ritmik-test`. The SDK builds the image in `build/modules/pedal-effects/ritmik-amp.llfx`. ABI 1.1, ID `0x5254414d`, version 1, 320 bytes of private state per stereo instance. The release file is 3,674 bytes. SHA-256 is `c0ec3bc91f57bb041fac59f0cdb3a958c426d305c1ca8071c6b8d34d6f3e878e`.

The regression runs the packaged pi32v2 instructions at 8 and 16 frames and compares PCM and final state with the native C build. It covers automation, channel switching, input rails, stereo isolation, silence, all tone-pot corners and gain response. In the isolated first-stage test, 9 kHz at a peak drive of 3 produced 6.5 dB less folded energy relative to the fundamental with ADAA enabled. The assembled amp was also exercised with Swanky Amp’s single-coil and humbucker DI recordings at their original levels. All eight modes stayed inside the PCM rails at default controls. The firmware register model restored the module from Flash at DMA8. Sustained IRQ headroom and listening comparisons with the reference amplifiers require a physical pedal.

## Model references

- 0xFX provides the Fullerton Clean, Tweed Blues, Citrus Roar and Meridian High Gain starting points. RITMIK uses its own embedded gain curves and a loaded passive network solver, with the black-panel Twin and 5F6-A component choices. [0xFX amp models](https://github.com/averagenative/0xFX/blob/5b248779c96dce6e64d0ed29cfa598014dc4d3c4/src/engine/internal/amp.c) · [MIT notice](LICENSE-0xFX.txt)
- Swanky Amp informed the choice of asymmetric preamp stages and a power-supply envelope with distinct charge and recovery times. Its reference input files exercise string attacks and held chords. [Stage implementation](https://github.com/resonantdsp/SwankyAmp/blob/f9b206a074b1c87ba23137d223586ab5feeaefed/src/dsp/stage.rs) · [DI recordings](https://github.com/resonantdsp/SwankyAmp/tree/f9b206a074b1c87ba23137d223586ab5feeaefed/verification/reference/input)
- ChowDSP documents a second-order ADAA implementation with an explicit sample delay and lookup-table cache. The LLFX uses a first-order divided difference with a midpoint fallback and eight shared curve segments. [ChowDSP waveshaper](https://github.com/Chowdhury-DSP/chowdsp_utils/blob/e97b826ef3de0b0fd92b15cb2e286076f678d8b9/modules/dsp/chowdsp_waveshapers/Waveshapers/chowdsp_ADAAWaveshaper.h)
- The Stomp circuit uses the single-bass-cap active Baxandall topology. [Circuit diagram](https://github.com/why-trv/yet-another-tonestack-calculator/blob/main/resources/schematics/tex/BaxandallActiveSingleBassCap.tex) · [Bassman 5F6-A circuit](https://github.com/why-trv/yet-another-tonestack-calculator/blob/main/resources/schematics/tex/Bassman5F6-A.tex)
