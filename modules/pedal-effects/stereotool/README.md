# STEREOTOOL

Zero-added-latency, synchronous stereo utility for the 48 kHz COMPUTE graph. CPU0, 56 bytes of instance state, no history buffers. The ABI 1.4 descriptor uses six byte-aligned fields.

| Control | Range | Default |
|---|---|---|
| GAIN | -24 to +24 dB, 1 dB steps | 0 dB |
| WIDE | 0 to 200% | 100% |
| PAN | L50 to C to R50 | C |
| MS XFORM | OFF / ON | OFF |
| L INVERT | OFF / ON | OFF |
| R INVERT | OFF / ON | OFF |

Order: input gain, width (M=(L+R)/2, S=(L-R)/2; scale S by WIDE/100), cosine stereo balance (unity at centre, attenuate the opposite channel), optional orthonormal M/S transform, output polarity. The M/S matrix is its own inverse, subject to quantization and headroom. There is no decorrelation or Haas delay. Mono input stays mono with neutral pan, transform and polarity. WIDE 0 and R INVERT ON produce differential mono. Do not feed this into headphones or a mono-summing output.

The four matrix coefficients are recalculated only when controls change and ramp over 64 frames (1.33 ms). Defaults pass all signed graph samples bit-for-bit. The matrix preserves intermediate floating-point headroom and saturates only at the LLFX bus boundary (+18.06 dB); the master/DAC remain independent.

`make stereotool-test` builds the package and exercises host and packaged pi32v2 model at 8 and 16 frames. Actual CPU deadline qualification requires a pedal.
