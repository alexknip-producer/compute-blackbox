# CAB OPEN

At 48 kHz, Cabinet selects 1x12 US OPEN, 2x12 BLUE, 4x12 GREEN, 4x12 T75, 4x12 V30, 1x12 CREAM or DI / BYPASS. Body adjusts the speaker resonance, Bright the two presence peaks, and Mic the cone roll-off and off-axis comb. All three controls default to 50. Volume runs from 0 to 200%, with unity at 100%. The pedal abbreviates the first model to `1x12 USOPEN` in its 11-character choice field.

Mode defaults to CAB, sending the cabinet output to both channels. LR MIX sends the left CAB input to the left output and the cabinet to the right. RECORDING sends the physical left input before Gate and effects to the left output, with the cabinet on the right. The speaker models process the average of their two inputs once. DI preserves the stereo input in CAB mode. Each instance uses 672 bytes of persistent state. The direct tap responds in the current frame. The filters, six cone modes and sparse mic and rear-wave taps run on CPU0 at DMA8 or DMA16.

The checked-in 48 kHz coefficients include the original model trims. Changing the tone controls evaluates a fitted approximation to OpenPocket's 4608-sample impulse-energy normalization. In a comparison with the upstream impulse responses at 648 settings, the largest observed level difference was 0.029 dB. The digital DI setting has unity gain at 100% Volume.

Build and test from the repository root with `make cab-open-test`. To regenerate the coefficients, install NumPy and run `python3 modules/pedal-effects/cab-open/generate.py /path/to/openpocket/engine` against the pinned source. The 4x12 V30 fit credits Phillipe P's GPL captures. [OpenPocket source](https://github.com/isod89/openpocket/blob/995c84b5df53aace5d83478e66e85b37d0fa4372/engine/px_dsp.c) · [LLFX package](../../../web/modules/pedal-effects-v1/CAB-OPEN.llfx)
