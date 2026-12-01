# NEBELMASCHINE

The dense release requires `m8-llfx-meta-01` or later and includes Ambient, Shimmer, Grain Cloud and AN-24.

A stereo granular processor for COMPUTE. It records the input into a rolling history and plays up to 16 overlapping grains, each with its own position, direction, glide and pan. The default patch plays 250 ms grains from about 300 ms behind the input. The pedal shows **NEBELMASCHINE** in the **SFX** category.

In the web editor, connect the pedal and open **+ ADD FX → Source → GitHub**. Select **NEBELMASCHINE** and **Install and add**. Save the preset to recall the chain. For footswitch ownership, install COMPUTE `m8-sync-01` or later with NEBELMASCHINE. [Web editor](https://alexknip-producer.github.io/compute-blackbox/editor.html) · [Installable LLFX](../../../web/modules/pedal-effects-v1/nebelmaschine.llfx)

## Controls

| LCD control | Action |
|---|---|
| GRAIN SIZE, DENSITY, SHAPE | Set duration (10–1000 ms), free-running launch rate (0.5–192 grains/s, exponential), and envelope. Shape goes from a plucked attack through a smooth bell at 50 to a flat top with tapered edges at 100. The original 0.5–80 grains/s range retains eight voices. The new upper range progressively opens the remaining eight. A full voice bank skips a launch. |
| PITCH, SPREAD, SCALE, REVERSE | Transpose by −24 to +24 semitones. Spread scatters each grain around that interval. Free spread reaches ±12 semitones. Octaves, fifths, major, minor and pentatonic choose intervals over up to two octaves each way. Reverse sets the percentage of grains that run backwards. |
| POSITION, SPRAY, SCAN | Position chooses 20–1300 ms of lookback. Spray adds a random 0–1000 ms. The read path stays inside the recorded loop. Frozen Scan moves the read position backward or forward by up to one second per second. STILL parks it. |
| FREEZE, FOOT MODE, HOLD | Freeze stops writes to the history, including feedback. Set it directly, learn it to a MIDI CC, or assign a footswitch. HOLD assigns the right switch. MOMENTARY freezes while held. LATCH toggles on each press. A manually selected FROZEN keeps the loop frozen after foot release. In Presets Mode, the assigned switch controls Freeze and an unassigned short tap navigates presets. On m8-live-feet-01 and later, a short release in Live Mode also navigates scenes. Hold both switches for the tuner. |
| MOTION RATE, MOTION DEP, GLIDE | A 0.02–5 Hz wave moves each new grain's position by up to ±200 ms and pitch by up to ±0.3 semitone. Glide sweeps each grain up or down by as much as an octave over its life. |
| TONE, FEEDBACK, DRY, WET | Tone sweeps from dark through open at 50 to a high-passed cloud. Feedback uses the original atmospheric return through 75. Above 75, it recirculates a bounded, envelope-weighted average of the grain reads, reaching 0.994 at maximum. Recording uses a soft knee before quantization. Dry scales the direct stereo input. Wet scales the granular return. Each offers Mute and −60 to +6 dB, with 1 dB steps from −52 dB up. Both default to −2 dB. The converter passes the guitar band at unity and the factory cloud uses 4.5 dB of wet makeup. The dense and high-feedback ranges taper the wet makeup and soften large peaks. |
| WIDTH | Each grain gets its own equal-power pan. Zero centers all grains. Maximum spreads launches across the stereo field. |
| SYNC, RHYTHM | FREE uses Density. Rhythm moves from irregular cloud spacing to an even pulse. Sync selects a whole, half, quarter, eighth, sixteenth or thirty-second note, including triplet (T) and dotted (D) variants. Each division follows preset or MIDI-derived Master BPM. The launch clock keeps its local phase. |

**AN-24** uses 79 ms grains, about 180 launches/s, a narrow pitch spread and feedback at 99 for a pulsing drone.

For a held pad, start with 450 ms grains, Width near 100%, Scale at FIFTHS and Hold on. Play a chord before holding the switch. For a microloop, try 60 ms grains, Shape 100, Spray 0 ms and Sync 1/16. Set Dry to Mute, Wet to 0 dB and Pitch to +12 for a fully shifted return.

## Processing and resources

The 48 kHz stereo dry path stays on the current sample. The recording is the average of the two input channels, converted to 24 kHz with NEBULA's fourth-order low-pass. Each grain reads 16-bit history with four-point Hermite interpolation. The engine interpolates a 65-point shape window, normalizes cloud gain by overlap, and filters the stereo wet return back to 48 kHz. Grains retain their phase and envelope when Freeze changes. If a trajectory crosses the moving recording boundary, that grain tapers locally across the join. Recording resumes with a 128-sample blend at 24 kHz. The write-head guard accounts for reverse and the full glide range. At extreme combinations of duration and transposition the engine shortens the grain to keep its trajectory inside the history.

| Resource | v6 |
|---|---|
| Private state | 66,280 bytes (64.73 KiB) per active instance, including 32,768 mono history samples (1.365 s). The host allocates state when it loads the slot. |
| Dry and wet transport | Zero extra buffered frames. The down/up filter pair adds about 3.28 full-rate samples of group delay at 1 kHz (0.068 ms). Position, pitch geometry and the grain envelope determine the audible onset. |
| Serial execution | CPU0 processes each DMA8 or DMA16 slice directly. The module submits zero CPU1 jobs. COMPUTE's single async wet lane adds returns to unity dry and can serve only one active or ringing effect. NEBELMASCHINE leaves the worker available for reverb and long CAB IR. |
| Observed PI32 peaks | 5,611 instructions per 8-frame call and 10,607 per 16-frame call in the packaged-instruction stress test, including parameter edits. Physical IRQ peaks in microseconds and AC791N load percentages still require a pedal. |

## Rebuild and verification

From the repository root, run the following commands on x86-64 Linux. The first command installs the pinned JieLi toolchain. The SDK checks the native entry, relocation-free text, packed controls and CRC.

```sh
sh tools/setup-toolchain.sh
make nebelmaschine
make nebelmaschine-test nebelmaschine-host-test
cmp build/modules/pedal-effects/nebelmaschine.llfx web/modules/pedal-effects-v1/nebelmaschine.llfx
```

The DSP test compares packaged PI32 samples against host C at DMA8/16. It checks full-scale dry, pitch, scale, reverse, glide, stereo width, freeze and tempo divisions. The M8 model edits all 23 parameters with the production LCD renderer, learns MIDI, writes and recalls a Flash preset, and exercises NEBELMASCHINE, POLY PITCH, long CAB IR and SCHWARZLOCH together under duplex USB at both sizes. The register-model clock is simulated. A board is required to measure headroom against a particular chain's DSP LIMIT.

## Source and license

Derived from NEBULA's granular core by the NEBULA and OpenPocket contributors, distributed under GPL-3.0-only. The November 2026 COMPUTE port changes the sample rates, memory layout, voice cap, window generation, routing and control interface. The amp and reverb are separate COMPUTE modules. [Upstream engine](https://github.com/isod89/pocket-nebula/tree/ae88e19f9cd84d693ef21ba43e204db8e92eef9a/firmware/apps/nebula) · [Upstream notices](https://github.com/isod89/pocket-nebula/blob/ae88e19f9cd84d693ef21ba43e204db8e92eef9a/NOTICE.md) · [GPL v3](../../../LICENSE)

The dense version uses 66,552 bytes of private state. In strict COMPUMULATOR
at 360 MHz on m8-snapshot32-02, the 192 grains/s patch with long enough grains
to fill all 16 voices and maximum feedback peaked at 45.9 µs on DMA8, with
120.8 µs of slack. AN-24 peaked at 45.4 µs. Both runs used guitar DI and
reported zero late blocks. These are emulator timings.
