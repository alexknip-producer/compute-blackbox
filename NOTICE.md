# Source provenance

The read-only source is alexknip-producer/pitschmaschine, branch experiment/low-latency, commit fc2443d3aec6a6c734499fff5af0f26485000a82. COMPUTE starts a separate history. Its application and integration code are distributed under GPL-3.0-only. Original notices and the following file-specific licenses apply. [Pinned source tree](https://github.com/alexknip-producer/pitschmaschine/tree/fc2443d3aec6a6c734499fff5af0f26485000a82) · [Upstream notices](https://github.com/alexknip-producer/pitschmaschine/blob/fc2443d3aec6a6c734499fff5af0f26485000a82/NOTICE.md)

| COMPUTE location | Source at the pinned revision | License and purpose |
|---|---|---|
| firmware/hardware/bsp | Selected firmware/bsp/chip files and boards/fm1/fm1_adc.h | MPL-2.0, felucca-bsp. Startup, exception/interrupt handling, timers, guards, Flash, GPIO, ADC and USB update transport. USB host source inclusion is conditional in COMPUTE. File headers credit Leo Kuroshita / Hügelton Instruments and individual contributors. |
| firmware/app.ld and firmware/loader | firmware/app.ld and loader/ | MPL-2.0, felucca-bsp. Simplified app map with the same boot addresses and stack guards. Recovery loader sources retain the upstream Black Box layout checks. |
| firmware/hardware/display.h, firmware/hardware/iis.h and firmware/hardware/iis_driver.h | Extracts from firmware/openpocket.c and firmware/px_audio.h | GPL-3.0-only. Board-specific SPI display, I2S driver API, GPIO and driver hooks. |
| firmware/hardware/font8x8.h | firmware/font8x8.h | Liberation Mono Bold rasterized glyphs. License and attribution in LICENSES/Liberation.txt. |
| firmware/usb/update.h | firmware/px_usb.h | GPL-3.0-only. Update handshake, staging and ROM recovery adaptation. |
| firmware/hardware/sdk/iis.bc | firmware/sdk/iis.bc, vendor cpu/wl82/liba/cpu.a, iis.c.o | Apache-2.0, JieLi AC79 SDK V1.2.0. This LLVM bitcode is required to build the board's verified driver interface. |
| firmware/hardware/sdk/packager | firmware/sdk/packager | Apache-2.0, JieLi AC79 SDK V1.2.0. uboot.boot, cfg_tool.bin and eq_cfg_hw.bin are required fields of a compatible UFW package. |
| tools/pxpkg.py, tools/mkloader.py, tools/lz4blk.py | Same paths | Felucca and OpenPocket package/loader tools. GPL-3.0-or-later for pxpkg.py and GPL-3.0-only for the other two. Packaging selects Black Box and the COMPUTE filename. |
| tools/setup-toolchain.sh | firmware/setup.sh | GPL-3.0-only. Vendor archive URL and digest pin. Downloaded compiler remains a separate dependency. |
| tools/latency_wav.py and tests/test_latency_wav.py | Same paths | GPL-3.0-only. Calibrated RME impulse analysis and synthetic fixture. |

The general license is in LICENSE. The BSP license is in firmware/hardware/bsp/LICENSE. The vendor license is in firmware/hardware/sdk/LICENSE-JieLi-Apache-2.0. The firmware packages are generated during the build. The installer includes two digest-pinned copies of normal COMPUTE builds. The reference packages used for comparison and rollback remain available from their original repository.

The standalone installer in `web/`, CLI flasher and MIDI adapter in `tools/`, and NOR/MIDI test fixtures in `tests/` are adapted from the pinned reference (docs/index.html, docs/pxota.js, docs/pxpkg.js, tools/flash.mjs, tools/midi-node.mjs, tests/devsim.c and tests/simpedal.mjs), GPL-3.0-only. The host and browser load the COMPUTE packages locally. The shared visual theme uses the system Terminal face and bundles VT323 under SIL OFL 1.1. [Installer notices](web/NOTICE.txt) · [Font license](web/fonts/OFL.txt)
