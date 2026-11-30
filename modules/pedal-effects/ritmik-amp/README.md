# RITMIK AMP

Install firmware **m8-llfx-04** or a later build supporting LLFX 1.4. In the editor, open **LLFX library → Amp → RITMIK AMP**, choose **Install / update**, then **Add to chain**. [Effect package, version 2](../../../web/modules/pedal-effects-v1/ritmik-amp.llfx)

**CHANNEL** selects one of four preamps. **STOMP** independently switches the tone stack for the selected channel. Both controls have named values on the pedal and in the web editor.

| CHANNEL | Voicing reference |
|---|---|
| CLEAN | Fender Twin Reverb, black-panel |
| BREAKUP | Fender Bassman 5F6-A |
| CRUNCH | Orange Rockerverb, dirty channel |
| LEAD | Peavey 5150, lead channel |

GAIN sets preamp drive. BASS, MID and TREBLE control the channel’s passive three-capacitor stack. STOMP ON replaces it at the same point in the signal path with an active Baxandall circuit and a 750 Hz mid bell. Its three controls are flat at 50. PRESENCE adjusts the upper range entering power-stage saturation. VOLUME follows the power stage. LOW CUT sets the input high-pass corner in Hz, from 20 to 250.

Each stereo lane has independent filter, clipping and supply-sag history. The channels share one piecewise-linear saturation table and its integral. First-order antiderivative antialiasing (ADAA) is applied at the input gain stage, followed by biased gain stages, interstage coupling, bandwidth limiting and a sagging power section. CLEAN places the tone stack before the recovery stage. BREAKUP, CRUNCH and LEAD place it after the preamp.

The module runs at native 48 kHz on CPU0, in place. The current input contributes to the current output frame. The ADAA stage averages the transfer function over two successive input values and has fractional small-signal group delay. There is no queued audio block, oversampling, cabinet, IR or NAM processing. Channel and Stomp changes fade out and back in over 64 frames each way. No second amp instance runs during a switch.

Version 1 presets retain the seven knob settings. On recall the firmware derives the channel from the upper bits of the old MODE value and Stomp from its low bit. A MIDI assignment to MODE now selects the channel. Stomp can be learned independently.

## Build and verification

Use the pinned JieLi toolchain and run `make abi14-test` for the DSP, loader, preset and editor regressions. The SDK builds the image in `build/modules/pedal-effects/ritmik-amp.llfx`. ABI 1.4, ID `0x5254414d`, version 2, 324 bytes of private state per stereo instance. The release file is 3,888 bytes. SHA-256 is `7ee54a0af20273a33cbbf2eb14a3e695930c6c3fe24b5075c6126f33c9585977`.

The regression runs the packaged pi32v2 instructions at 8 and 16 frames and compares PCM and final state with the native C build. It covers automation, channel switching, input rails, stereo isolation, silence, all tone-pot corners and gain response. In the isolated first-stage test, 9 kHz at a peak drive of 3 produced 6.5 dB less folded energy relative to the fundamental with ADAA enabled. The assembled amp was also exercised with Swanky Amp’s single-coil and humbucker DI recordings at their original levels. All four channels with each Stomp setting stayed inside the PCM rails at default controls. The firmware register model restored the module from Flash at DMA8. Sustained IRQ headroom and listening comparisons with the reference amplifiers require a physical pedal.

## Model references

- 0xFX provides the Fullerton Clean, Tweed Blues, Citrus Roar and Meridian High Gain starting points. RITMIK uses its own embedded gain curves and a loaded passive network solver, with the black-panel Twin and 5F6-A component choices. [0xFX amp models](https://github.com/averagenative/0xFX/blob/5b248779c96dce6e64d0ed29cfa598014dc4d3c4/src/engine/internal/amp.c) · [MIT notice](LICENSE-0xFX.txt)
- Swanky Amp informed the choice of asymmetric preamp stages and a power-supply envelope with distinct charge and recovery times. Its reference input files exercise string attacks and held chords. [Stage implementation](https://github.com/resonantdsp/SwankyAmp/blob/f9b206a074b1c87ba23137d223586ab5feeaefed/src/dsp/stage.rs) · [DI recordings](https://github.com/resonantdsp/SwankyAmp/tree/f9b206a074b1c87ba23137d223586ab5feeaefed/verification/reference/input)
- ChowDSP documents a second-order ADAA implementation with an explicit sample delay and lookup-table cache. The LLFX uses a first-order divided difference with a midpoint fallback and eight shared curve segments. [ChowDSP waveshaper](https://github.com/Chowdhury-DSP/chowdsp_utils/blob/e97b826ef3de0b0fd92b15cb2e286076f678d8b9/modules/dsp/chowdsp_waveshapers/Waveshapers/chowdsp_ADAAWaveshaper.h)
- The Stomp circuit uses the single-bass-cap active Baxandall topology. [Circuit diagram](https://github.com/why-trv/yet-another-tonestack-calculator/blob/main/resources/schematics/tex/BaxandallActiveSingleBassCap.tex) · [Bassman 5F6-A circuit](https://github.com/why-trv/yet-another-tonestack-calculator/blob/main/resources/schematics/tex/Bassman5F6-A.tex)
