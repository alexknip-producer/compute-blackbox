# COMPUTE 0.2.0

Standalone digital RAW THRU firmware for the M-VAVE Black Box with AC791N and the supported 1 MiB flash layout. The front panel shows Master level, gain in dB, a red latched CLIP and DMA status. The default M2 image starts the original 44.1 kHz, 24-bit I2S, DMA64 RAW THRU route. All six M2 configurations await physical qualification. Experimental controls are available in separately labeled bench images. [Matrix and evidence](docs/DEVELOPMENT-STATE.md)

## Build and test

On x86-64 Linux install Git, a C compiler, Make, Python 3, curl, xz and CA certificates. From the repository root run the following commands. The setup script checks the JieLi archive SHA-256 before unpacking it.

```sh
sh tools/setup-toolchain.sh
make check
```

For an existing installation use `JIELI_TOOLCHAIN=/absolute/path/to/toolchain make check`. For host-only checks use `make test`. The target build uses JieLi pi32v2 clang 4.0.1. Generated files are under `build/`. The installable pair is `COMPUTE-0.2.0-baseline-BlackBox.fwsc` and `manifest.json`. The raw app binary and ELF are for inspection. The repository builds both the app and the RAM update loader from their own sources, with the four vendor inputs listed in NOTICE.md.

For the controlled experiments, run `make bench` to build and verify six cold-start configurations in performance and trace variants. See [BENCH.md](docs/BENCH.md) for the baseline-first procedure, instrumentation and acceptance thresholds. Task 01 is reproducible from the tag `task01-m0-m1`.

## Controls

Turn the physical Master knob. At 0% the settled output is silent. At 50% each 24-bit PCM slot passes at unity. At 100% gain reaches +12 dB. A change ramps over 128 stereo frames. CLIP lights if either actual post-gain sample exceeds the output range, and clears when the displayed Master setting changes. FAULTS counts detected DMA anomalies. Hold HOME for two seconds to enter USB ROM recovery. A USB-MIDI update can also be requested from the running firmware.

## Update and rollback

The package targets the Black Box layout with the app area at 0x4000, as used by LL 964. Factory Black Box V22 and later use a different flash layout. The retained loader checks the device's own flash head before writing the application. Keep a known-working rollback package and stable power available for the bench.

The pinned Pitschmaschine host utility supports the COMPUTE USB name and on-wire identity. In the commands below, start in the COMPUTE root. Run the MIDI utility on the computer physically connected to the pedal. The simulated update uses the same host utility.

```sh
git clone https://github.com/alexknip-producer/pitschmaschine.git ../pitsch-reference
git -C ../pitsch-reference checkout --detach fc2443d3aec6a6c734499fff5af0f26485000a82
npm ci --prefix ../pitsch-reference/tools
node ../pitsch-reference/tools/op.mjs flash --dry-run --manifest "$PWD/build/manifest.json" --package "$PWD/build/COMPUTE-0.2.0-baseline-BlackBox.fwsc"
```

A dry run verifies package integrity and device identity. Independently confirm the supported hardware revision and flash layout. For an intentional bench install use the same command with `--confirm-flash` in place of `--dry-run`. For rollback select the reference manifest and package in `../pitsch-reference/docs/firmware/low-latency/`. If interrupted while the update loader is running, use the pinned host's rescue mode with the explicit package and manifest. Mask-ROM UBOOT requires the documented ROM rescue procedure and a firmware image matching the device. [Reference recovery procedure](https://github.com/alexknip-producer/pitschmaschine/blob/fc2443d3aec6a6c734499fff5af0f26485000a82/docs/RESCUE.md)

## Project records

- [Architecture and complete project vision](docs/COMPUTE-SPEC.md)
- [Milestones and exit criteria](docs/ROADMAP.md)
- [Source audit, measurements and test evidence](docs/DEVELOPMENT-STATE.md)
- [Hardware and RME validation procedure](docs/BENCH.md)
- [Handoff and next-chat prompt](docs/HANDOFF.md)
- [Source licenses and provenance](NOTICE.md)
