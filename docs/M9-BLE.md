# M9 BLE Foundation

The current diagnostic build is **m9-ble-04**, based on the published m9-ble-03 DMA recovery image. [Install m9-ble-04](https://alexknip-producer.github.io/compute-blackbox/?version=m9-ble-04) · [Roll back to m9-ble-03](https://alexknip-producer.github.io/compute-blackbox/?version=m9-ble-03)

## Black Box baseband and VCO investigation

The supplied **physical m9-ble-02** report stopped at stage 19, group 15, E11. VM sector `0x000BD000` provided all four trims. PLL and BASE matched before the END comparison failed. The expected exclusive END was `0x01C045E8`, the observed value was zero. `0x00BBD001` is the encoded last RF/BBP operation. The failing MMIO address is `0x0002FCBC`. Six comparator probes ended at band 58 with `0x00020081` (low).

**Baseband.** The vendor BlackBox_023 image writes BLE enable, CON=1 and **T34=0x0901** starting at XIP `0x020602B0`. It zeroes an allocation of `0xE7E` bytes, writes its base to `0x2FC84` and its exclusive end to `0x2FCBC` (stores at `0x02060324` and `0x0206032A`), then configures the buffers and IRQs. There is no END comparison in this sequence. The AC791N controller's `le_hw_init` also writes a byte address plus allocation length. Optimist's FM-1 V15 boot trace shows BASE/END `0x01C26480/0x01C272E2` and T34=0x0A01. COMPUTE now uses the Black Box T34 value. Its BB object is word-aligned, its offsets fit in 16 bits and its exclusive end coincides with the start of the distinct PLL table. Factory examples accept a halfword boundary for END. There is no evidence for rounding up into the PLL table. [BlackBox_023 vendor package](https://yms-file-store.oss-cn-hongkong.aliyuncs.com/software/firmware/BlackBox.fwsc) · [AC791N controller](https://github.com/isod89/openpocket/blob/995c84b5df53aace5d83478e66e85b37d0fa4372/third_party/jieli-ble/btctrler/RF_ble.c.bc) · [Optimist V15 trace](https://github.com/w0ts/optimist/blob/0aa4a2116330931edfe1be3dfe4077bbf44bbe97/docs/ble-traces/v15-boot-ble-mmio.txt#L127)

**Readback and rollback.** Capture END after the store and a core sync, then sample PLL, BASE, END, T34 and both guards after baseband setup, before link start and IRQ unmask. A transient first sample is a warning if the final checks pass. A final mismatch still returns to OFF. The vendor image inspected has SHA-256 `67b087c9bd2aae98f09d63d70a6ab7fbe54826c4389b0dc874a4f183ab84415c`. The stock writes and a successful CPU-side bounds check cannot establish what the Black Box DMA engine latched. Guard values at startup can only show corruption that already happened. Write-only semantics and the cause of the owner's zero remain open.

**RF.** Optimist bisects bands 0–63 at a captured fine code. Comparator bit 17 requests a higher band, bit 18 a lower band, neither marks an in-range sample. Both asserted now end the diagnostic search with no lock. Every probe retains its band and raw word. V23 at `0x0207F590` selects command 1 by replacing the upper nibble at `0x11968`, then pulses `0x11978` eight times. The old OR could preserve stale command bits. This build follows V23. The user's last comparator alone cannot distinguish settling time, an in-between threshold, or range error. No stale nibble was measured on the reported unit.

V23's calibration at `0x0203DB26` probes coarse triples across the seven-bit band field, then sweeps the fine divider per bank. Its latch routine at `0x0203DA4C` scales its delay loops with clock settings. Pocket Onyx uses that style of bank table to patch RF LUT command 0xD, entries 0–127, bank bits [15:9]. Its reported working delays are board-specific. COMPUTE retains Optimist's nominal 2 µs edge / 50 µs settle and captured final band and LUT. The search result is diagnostic only. Even a successful probe at one frequency cannot supply a per-channel calibration table. The LUT and timings still need validation on Black Box. [Pocket Onyx calibration and LUT](https://github.com/28spawn/Pocket-Onyx/blob/d9dc07590eacd2bd66a66b56670598f3f62e2eda/custom-fw/src/board/ble_radio.c#L315) · [Optimist RF HAL](../third_party/optimist-ble/hal/fm1_ble_rf.h)

**On the pedal.** Set fixed DMA8, connect the USB editor, enable Bluetooth once in Peripheral mode and open **Diagnostics → Read Bluetooth Diagnostic → Copy Report** before retrying or cycling power. Reading uses the existing USB MIDI session and editor lock. It returns the retained startup snapshot on request, including while OFF. Check that USB and audio recover at the original DMA size. If the pedal reaches Advertising, run an **active** BLE scan and record the displayed COMPUTE name, address, advertising/scan-response data and RSSI. A live scanner result is needed to establish radio visibility. Repeat at DMA16. With E11, record both END samples, PLL, BASE, T34 and guards. With a VCO warning, retain every probe. [Open USB editor](https://alexknip-producer.github.io/compute-blackbox/editor.html)

SysEx command 58 offset 0 retains the 14-word m9-ble-02 response. Offset 1 returns that prefix plus 20 little-endian words in one reply. The extension contains sample-valid flags (bit 0 immediate, bit 1 pre-start), expected PLL/BASE/END, immediate END, final PLL/BASE/END, head/tail guards, two packed band words (one byte per probe, low byte first), final T34 and seven raw comparator words. The CLI and editor fall back to the legacy report when the device rejects offset 1. Capturing touches only radio startup. Reading diagnostics does not start the radio or schedule polling.

The packaged m9-ble-04 passed the strict DMA8 and DMA16 startup scenarios (104,000 simulated audio frames each, empty VM, menu re-entry, legacy and extended USB reports), host RF fault injection and warm rollback, and package CRC/identity checks. Chromium exercised manual read and clipboard copy with simulated USB. These checks do not measure analog RF lock, advertising or interrupt margin on silicon.

## Startup diagnostics in m9-ble-02

Opening Settings → Bluetooth with the switch OFF reads the menu state and the last diagnostic. Pushing the switch parks audio and CPU1 during factory VM reads and the RF crystal ramp, then resumes the previous DMA configuration. Expect an audible pause during this operation. The driver releases the shared clock gates before programming the front end, checks the PLL and baseband DMA register readbacks and checks guard words around the DMA buffers. On failure it releases the hardware acquired so far and returns to OFF.

The LCD shows the error, initialization stage and RF group. With the pedal connected over USB, run `npm ci --prefix tools` once, then `node tools/ble-diag.mjs` from the checkout. This read-only SysEx query also reports the operation, register address, factory sector, trim mask, expected/read-back values and VCO scan result. Record the LCD and USB report before another enable attempt. A warm watchdog restart during a radio session retains the last stage in SRAM and boots with Bluetooth OFF. Power loss may erase the report.

| LCD code | What to check |
| --- | --- |
| E01 / E02 / E03 | Missing factory trims, raw VM read error, or factory record 187 checksum |
| E04 / E05 / E06 / E07 | Shared RF clock gates, BBP timeout, RF SPI timeout, or RF program opcode |
| E08 / E09 / E10 / E11 / E12 | DMA region or guards, PLL table address, baseband start address, end address, or engine enable bits |
| E13 / E14 | Reset during an active radio session, or audio pause/resume failure |

On the affected unit, enter and leave Bluetooth Settings repeatedly while OFF. Enable once with audio passing. If it fails, check audio and USB MIDI, record the diagnostic, leave with a double HOME tap and reopen the menu. It should show OFF and the same error until the next attempt. Repeat at fixed DMA8 and DMA16. RF lock, a working MIDI link and the cause of the original m9-ble-01 failure require measurements from the pedal.

## Pedal controls

Open **Settings → Bluetooth**. A fresh install shows only the **Bluetooth → OFF** switch. Push PARA to enable it. Turn PARA to select rows and push to act. Double-tap HOME to go back.

- **Peripheral** advertises the name shown on **Device name**. Connect from a BLE-MIDI host or put a Chocolate Plus in H mode. The **Disconnect** action appears once a host connects.
- **Central** discovers nearby BLE-MIDI peripherals from **Scan devices**. Set a Chocolate to BLE-MIDI mode and close any phone app connected to it. Pick the controller from the list. **Connect** reuses the saved selection. **Disconnect** ends the current session and cancels its retry. **Auto reconnect** enables retries after link loss and connection to the saved controller when Central starts. **Forget device** clears the saved selection and the session keys. The status shows the PIN if the peer asks for passkey pairing.
- Role, enable state, saved controller and auto-reconnect are global. They survive reboot and are separate from the LLP. A preset or scene change keeps the BLE session. SMP keys are kept for the active radio session. A peer that requires a bond may pair again after the radio restarts. A reset during a BLE session next boots with Bluetooth OFF.
- Keep the pedal on USB for the editor and firmware updates. M9 uses one BLE MIDI port. A later controller link and editor link can have separate roles and port IDs in this settings section.

Explicit saves in Bluetooth settings use the existing global NOR preferences pause. Configure them before measuring uninterrupted audio. The Bluetooth settings journal occupies spare bytes of the panel preferences sector at 0x9A000. Panel changes in M9 preserve the latest Bluetooth record. The standalone M8 firmware can rewrite the panel sector in its old format.

## Image and memory

Build with `make m9-ble`. Use `make m8` for the BLE-free image. The build uses the pinned [Optimist sources and notices](../third_party/optimist-ble/README.md).

| Measured from the linked image | M8 baseline | m9-ble-01 | m9-ble-02 |
| --- | ---: | ---: | ---: |
| App Flash bytes | 167,768 | 212,396 | 214,824 |
| Lower SRAM `.ble` | 0 | 8,152 | 7,928 |
| Main SRAM `.bss` bytes | 98,088 | 98,088 | 98,088 |
| Main SRAM `.data` bytes | 168 | 172 | 172 |
| RAM code bytes | 3,460 | 3,496 | 3,496 |
| Upper SRAM `.noinit` bytes | 14,356 | 14,360 | 14,684 |

Compared with m9-ble-01, m9-ble-02 adds 2,428 bytes of app Flash and 100 bytes across linked SRAM sections. The 239,424-byte app slot has 24,600 bytes free. Menu state and reset diagnostics reside in upper SRAM. The baseband control block and buffers use 1,508 bytes at 0x01C04004. The 972-byte PLL table begins at 0x01C045E8. The linker allocates BLERAM in `[0x01C04000, 0x01C07F00)`. Its used section ends at 0x01C05EF8. The SPL update header at `0x01C02000`, entry debug scratch at `0x01C07F00` and RAM loader at `0x01C0A800` lie outside it. The loader matches the M8 binary. Radio startup checks baseband and PLL register readback before enabling its IRQs. The driver requires valid unit RF calibration from factory VM.

DSPPOOL, Flash library, preset slots and module size limit retain their bounds. The RF startup burst must execute inside the existing guarded RAM code window. Its placement and alignment consume 32 bytes of the dynamic executable LLFX arena. Radio IRQ 29/45 run on CPU0 at priority 1, below TIMER5 at 2 and ALNK at 3. OFF masks both lines, stops the link and disables the baseband. No radio polling runs in OFF. CPU1 continues to run the existing DSP and ASRC jobs.

## Hardware acceptance

1. Cold-boot M9 with Bluetooth OFF. Check clean 48 kHz audio, both USB audio directions, USB MIDI/editor and ordinary USB update discovery. Record an OFF baseline at FIXED DMA16 and DMA8 with parameter edits, MIDI Clock and representative presets.
2. With the instrument quiet, enable Peripheral. Test Chocolate Plus (H) and a BLE-MIDI host. In Central, test a regular Chocolate in MIDI mode. Check Learn, scene CC, PC, LLFX MIDI IN/OUT and BIDIRECTIONAL MIDI including BLE Clock. Switch presets and scenes while connected. Turn the controller off and back on, test manual disconnect, then Forget and rescan.
3. At both fixed DMA sizes repeat with USB duplex, the USB editor, a MIDI burst and Wet Lane delay, Long CAB and NAM. Log max IRQ time, actual DMA size, run faults, missed CPU1 jobs, USB XRUNs and audible gaps. Include radio scan, connection, timeout, settings save and turning the radio OFF. A muted NOR save is an explicit setting operation. Assess uninterrupted streaming with settings held constant.
4. Verify a warm reset from an active session leaves Bluetooth OFF with USB available. Cold-boot after normal shutdown and check the remembered role, device and retry setting. If the panel reports missing RF calibration or radio failure, record the board revision and USB build ID. Compare against the OFF run before claiming any BLE latency budget.

Run `make m9-ble-test` for injected RF/MMIO failures and warm reset. Run `python3 tests/ble_startup.py build/m9-ble-04/*.fwsc 8` and repeat with `16` to exercise panel input, an empty factory VM, audio before and after the failure, menu re-entry and the exact USB diagnostic in the packaged firmware.

Software validation covers BLE transport queues, sender timestamp wrap, overflow and the Chocolate advertisement fallback. The host model covers USB Audio, MIDI Router, Wet Lane, Long CAB and NAM admission. The actual Black Box radio, links and DMA timing with BLE active await hardware acceptance.
