# M9 BLE Foundation

Install the [experimental m9-ble-02 startup fix](https://alexknip-producer.github.io/compute-blackbox/?version=m9-ble-02) with Chrome or Edge and a USB data cable. The same installer provides [rollback to the default m8-panel-library-01](https://alexknip-producer.github.io/compute-blackbox/?version=m8-panel-library-01) and the [previous m9-ble-01 experiment](https://alexknip-producer.github.io/compute-blackbox/?version=m9-ble-01). All three use the existing 1 MiB Black Box layout with the app directory at 0x4000.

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

Run `make m9-ble-test` for injected RF/MMIO failures and warm reset. Run `python3 tests/ble_startup.py build/m9-ble-02/*.fwsc 8` and repeat with `16` to exercise panel input, an empty factory VM, audio before and after the failure, menu re-entry and the exact USB diagnostic in the packaged firmware.

Software validation covers BLE transport queues, sender timestamp wrap, overflow and the Chocolate advertisement fallback. The host model covers USB Audio, MIDI Router, Wet Lane, Long CAB and NAM admission. The actual Black Box radio, links and DMA timing with BLE active await hardware acceptance.
