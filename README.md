# COMPUTE 0.2.2

Standalone digital RAW THRU firmware for the M-VAVE Black Box with AC791N and the supported 1 MiB flash layout. The front panel shows Master level, gain in dB, a red latched CLIP and DMA status. The default M2 image starts the original 44.1 kHz, 24-bit I2S, DMA64 RAW THRU route. All six M2 configurations await physical qualification. Experimental controls are available in separately labeled bench images. [Matrix and evidence](docs/DEVELOPMENT-STATE.md)

## NEBELMASCHINE

NEBELMASCHINE is an eight-voice granular effect for COMPUTE. In the editor, choose **+ ADD FX → GitHub → NEBELMASCHINE → Install and add**. The pedal displays **NEBEL** in the **SFX** category. [Download nebelmaschine.llfx](https://raw.githubusercontent.com/alexknip-producer/compute-blackbox/m3-development-48k/web/modules/pedal-effects-v1/nebelmaschine.llfx) · [Controls and source](modules/pedal-effects/nebelmaschine/) · [Open the editor](https://alexknip-producer.github.io/compute-blackbox/editor.html)

**NAM** runs mono A2-Lite at 48 kHz. Import captures from **Add FX → Local LLFX / NAM**, then select a capture with Model. [Installable NAM](web/modules/pedal-effects-v1/NAM-DUAL.llfx) · [Controls, import and emulator test](modules/nam/)

## Build and test

On x86-64 Linux install Git, a C compiler, Make, Python 3, curl, xz and CA certificates. From the repository root run the following commands. The setup script checks the JieLi archive SHA-256 before unpacking it.

```sh
sh tools/setup-toolchain.sh
make check
```

For an existing installation use `JIELI_TOOLCHAIN=/absolute/path/to/toolchain make check`. For host-only checks use `make test`. The target build uses JieLi pi32v2 clang 4.0.1. Generated files are under `build/`. The installable pair is `COMPUTE-0.2.2-dma-start-BlackBox.fwsc` and `manifest.json`. The raw app binary and ELF are for inspection. The repository builds both the app and the RAM update loader from their own sources, with the four vendor inputs listed in NOTICE.md.

To reproduce the archived 0.2.0 matrix, check out the M2 handoff revision in docs/HANDOFF.md. For the controlled experiments, run `make bench` to build and verify six cold-start configurations in performance and trace variants. See [BENCH.md](docs/BENCH.md) for the baseline-first procedure, instrumentation and acceptance thresholds. Task 01 is reproducible from the tag `task01-m0-m1`.

## COMPUMULATOR

Run the M8 package and compiled LLFX on two emulated pi32v2 cores, feed a 48 kHz DI WAV through the codec or USB reamp, and compare DMA deadlines and PCM across builds. With the JieLi toolchain and Rust installed, `make compumulator-example` runs a complete strict-mode session and `make compumulator-test` exercises the headless workflow. [CLI, scenarios and profiling guide](docs/COMPUMULATOR.md)

## Play KENTAUR after power-off

Circuit-modelled germanium overdrive inspired by the original Klon Centaur.

Install KENTAUR v4 from **LLFX library → Drive** in the editor on current M8 firmware. Choose **Install / update**, add it to the chain and save the preset for power-on recall. The default controls are GAIN 45, TREBLE 50, LEVEL 50 and MIX 100. For a temporary load, use the CLI below on compatible firmware. [Editor](https://alexknip-producer.github.io/compute-blackbox/editor.html#library) · [KENTAUR.llfx](web/modules/pedal-effects-v1/KENTAUR.llfx)

```sh
npm ci --prefix tools
node tools/load-llfx.mjs "KENTAUR.llfx" 1 serial
```

The effect screen opens after loading. Turn PARA to choose GAIN, TREBLE, LEVEL or MIX, press to edit, turn to change the value and press to finish. DOWN toggles the selected instance. Hold both feet for 0.7 seconds to tune. The Master screen shows the one-second CPU0 load and CPU1 at 0% while stopped. Select **CPU usage** with PARA for DMA timing and press again to reset the run. [DMA bench builds and readings](docs/DEVELOPMENT-STATE.md#m5-dma-diagnostics) Restart clears temporary loads and restores the first playable installed module at its defaults. Use `make kentaur` to build the module independently and `make m6-accept installer-check` to reproduce the storage, update, loader and circuit checks. The NOR test uses zlib development headers. [LLFX format, ABI and SDK](sdk/llfx/README.md) · [Software results](docs/DEVELOPMENT-STATE.md#kentaur)

## Experimental M4 guitar routing

`make m4-dev` builds and verifies `m4-route-02` at 48 kHz / DMA16. The route can run a serial chain or split the post-gate input into two independently weighted chains, then mix their outputs before tuner mute and Master. It prepares memory for the active instances before audio starts. Host tests exercise 12 and 16 serial processors and a 12 + 4 parallel split. The installer image boots with the direct guitar path. M5 adds the playable KENTAUR and its controls. [Install m4-route-02](https://alexknip-producer.github.io/compute-blackbox/?version=m4-route-02)

## Experimental M3 core services

`make m3-dev` builds `m3-core-04` at 48 kHz/DMA16. It includes the standalone Smart Gate, raw-input tuner and an experimental stereo USB Audio implementation. The host model exercises 44.1 and 48 kHz. Windows showed both Input and Output on m3-core-03. The current image uses the factory V21 USB product name BlackBox and application VID:PID 3654:7756. Physical 48 kHz capture and playback are pending. `make m3-trace` builds the matching instrumentation image. The direct gate-only trial and its controls are in the bench record. Formal physical M2 and M3 exit remain open. [Operator trial and panel controls](docs/BENCH.md#integrated-m3-bench) · [Firmware and debug artifacts](docs/HANDOFF.md)

## Controls

Turn the physical Master knob. At 0% the settled output is silent. At 50% each 24-bit PCM slot passes at unity. At 100% gain reaches +12 dB. A change ramps over 128 stereo frames. CLIP lights if either actual post-gain sample exceeds the output range, and clears when the displayed Master setting changes. FAULTS counts detected DMA anomalies. On current M3 builds turn PARA to choose a service and press to open it. Hold both footswitches for 0.7 s to tune silently. The pedal outputs and USB guitar send fade back on exit. Tap HOME to return. The running M3 image enters ROM recovery on a two-second HOME + FX hold. The older M2 firmware uses HOME alone. A USB-MIDI update can also be requested from the running firmware.

## Install and update

The package targets the Black Box layout with the app area at 0x4000, as used by LL 964. Factory Black Box V22 and later use a different flash layout. The retained loader checks the device's own flash head before writing the application. Keep the pedal powered throughout the update.

For live control, open [Copilot](https://alexknip-producer.github.io/compute-blackbox/editor.html#copilot) in Android Chrome and connect the Black Box over USB OTG. Install **m8-copilot-01** or a compatible later build. Tap A–D to switch scenes. Tap either arrow to immediately load the previous or next saved preset. Empty slots are skipped. **Tuner** follows the pedal’s own tuner, including the two-footswitch hold. The fullscreen control and screen wake lock use the browser’s support.

Open the [COMPUTE firmware installer](https://alexknip-producer.github.io/compute-blackbox/) in Chrome or Edge, or use the local copy below. The published packages are experimental developer builds. Connect reads the USB-MIDI identity. The page selects the latest public build by default. The standalone [COMPUTE editor](https://alexknip-producer.github.io/compute-blackbox/editor.html) edits the live chain, named presets and scenes over USB-MIDI and installs modules from the GitHub catalog. See the [pedal controls and LLP format](docs/LLP.md). The Task 03 Smart Gate trial is available through its link in docs/BENCH.md. For a pedal reporting Audio stopped / TX DMA address, select 0.2.2 dma-start. This package corrects the write-only register check at startup and in the callback. Its LCD retains the failed startup stage. This M6 build reports BlackBox_972. The first M6 build reports BlackBox_971. M6 updates preserve installed effects. Selecting a pre-M6 firmware restores the old application slot and erases those effects. Select the intended build by its package label and digest, then verify the version on the pedal display. Physical qualification remains open. With a matching update loader already running, select the interrupted package and use Resume.

Without a USB stream, MINIMAL can try DMA8 when the sum of cold probe peaks and service allowances is within 120% of the nominal period. At runtime three pressure events with fewer than 32 clean blocks between them trigger a new decision at 98% of the measured window. A clean manual DMA8 run can qualify the same graph for MINIMAL.

The graphical build includes the CAB host introduced in `m8-cab-01`. Connect in the editor, install a Cabinet IR in the LLFX Library, then install CAB and add it to the chain. Short uses the first 512 taps. Long enables the CPU1 tail up to 8192 taps and can share CPU1 with Digital Delay. The editor reports IRQ peak, DMA faults, missed returns and dropped input blocks. One active CAB is supported. IR replacement uses the existing Soft Mute for NOR access. DMA8 timing with CAB still needs physical qualification.


The page, Web MIDI transport, pinned manifests, packages and font are served from this repository. To use it locally, run `python3 -m http.server 8080 --directory web` and open `http://localhost:8080` on the computer connected to the pedal. The shared COMPUTE visual style is a near-black background with Computerwelt yellow type and accents, with Screen 48 or bundled Silkscreen on the installer. Reuse `web/compute.css` for installer and editor screens.

For a command-line check from the same computer:

```sh
npm ci --prefix tools
node tools/flash.mjs --dry-run
```

The CLI also defaults to the latest public package. For a different build, use `--manifest PATH --package PATH` together. Use the same arguments with `--confirm-flash` for an intentional install on the supported layout. For the historical LL 964 rollback, supply the saved, verified LL 964 pair explicitly. An interrupted installation can use `--rescue --confirm-flash` with the matching manifest and package. A device already in mask-ROM UBOOT needs its board-specific ROM recovery image and procedure.

Run `make installer-check` with Node 22+ for the firmware checks, browser catalog and connection tests, and offline install/rollback simulation. The original LL 964 comparison also accepts the path to an archived reference checkout. The CLI, page and default tests run independently of that checkout.

## Project records

- [Architecture and complete project vision](docs/COMPUTE-SPEC.md)
- [Milestones and exit criteria](docs/ROADMAP.md)
- [Source audit, measurements and test evidence](docs/DEVELOPMENT-STATE.md)
- [Hardware and RME validation procedure](docs/BENCH.md)
- [Working build and current handoff](docs/HANDOFF.md)
- [Source licenses and provenance](NOTICE.md)

From a NAM or CAB IR block in the web editor, choose **Browse TONE3000**, select a tone and choose the file to install. CAB replaces the selected shared IR slot using its current Short or Long setting. Downloaded files are cached in the browser per account and file revision. Save the preset for offline recall. Powered by [TONE3000](https://www.tone3000.com).

The Select flow uses one public COMPUTE client ID in `web/editor.html` for both formats. Serve `web/tone3000-callback.html` alongside the editor and register its exact HTTPS URL in the TONE3000 application settings. The redirect for GitHub Pages is `https://alexknip-producer.github.io/compute-blackbox/tone3000-callback.html`. [Official API and integration terms](https://www.tone3000.com/api)
