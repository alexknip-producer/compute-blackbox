# M9 BLE Foundation

Choose **Experimental M9 · BLE MIDI Foundation** in the installer’s **Firmware version** menu, or open the [direct link to m9-ble-01](https://alexknip-producer.github.io/compute-blackbox/?version=m9-ble-01). Use Chrome or Edge and a USB data cable to install. The default installer build remains m8-panel-library-01. Use the same USB installer to roll back. The target is the existing 1 MiB Black Box layout with the app directory at 0x4000.

## Pedal controls

Open **Settings → Bluetooth**. A fresh install shows only the **Bluetooth → OFF** switch. Push PARA to enable it. Turn PARA to select rows and push to act. Double-tap HOME to go back.

- **Peripheral** advertises the name shown on **Device name**. Connect from a BLE-MIDI host or put a Chocolate Plus in H mode. The **Disconnect** action appears once a host connects.
- **Central** discovers nearby BLE-MIDI peripherals from **Scan devices**. Set a Chocolate to BLE-MIDI mode and close any phone app connected to it. Pick the controller from the list. **Connect** reuses the saved selection. **Disconnect** ends the current session and cancels its retry. **Auto reconnect** enables retries after link loss and connection to the saved controller when Central starts. **Forget device** clears the saved selection and the session keys. The status shows the PIN if the peer asks for passkey pairing.
- Role, enable state, saved controller and auto-reconnect are global. They survive reboot and are separate from the LLP. A preset or scene change keeps the BLE session. SMP keys are kept for the active radio session. A peer that requires a bond may pair again after the radio restarts. A reset during a BLE session next boots with Bluetooth OFF.
- Keep the pedal on USB for the editor and firmware updates. M9 uses one BLE MIDI port. A later controller link and editor link can have separate roles and port IDs in this settings section.

Explicit saves in Bluetooth settings use the existing global NOR preferences pause. Configure them before measuring uninterrupted audio. The Bluetooth settings journal occupies spare bytes of the panel preferences sector at 0x9A000. Panel changes in M9 preserve the latest Bluetooth record. The standalone M8 firmware can rewrite the panel sector in its old format.

## Image and memory

Build with `make m9-ble`. Use `make m8` for the BLE-free image. The build uses the pinned [Optimist sources and notices](../third_party/optimist-ble/README.md).

| Measured from the linked image | M8 baseline | M9 |
| --- | ---: | ---: |
| App Flash bytes | 167,768 | 212,396 |
| Lower SRAM `.ble` | 0 | 8,152 |
| Main SRAM `.bss` bytes | 98,088 | 98,088 |
| Main SRAM `.data` bytes | 168 | 172 |
| RAM code bytes | 3,460 | 3,496 |
| Upper SRAM `.noinit` bytes | 14,356 | 14,360 |

M9 adds 44,628 bytes of app Flash and 8,196 bytes in linked SRAM sections. The 239,424-byte app slot has 27,028 bytes free. The baseband control block and buffers use 1,508 bytes of BLERAM, including their 16-bit offsets from the base. The 972-byte PLL table is in the same region. The linker allocates BLERAM in `[0x01C04000, 0x01C07F00)`. The actual section ends at `0x01C05FD8`. The SPL update header at `0x01C02000`, entry debug scratch at `0x01C07F00` and RAM loader at `0x01C0A800` lie outside it. The loader matches the M8 binary. Radio startup checks baseband and PLL register readback before enabling its IRQs. The driver requires valid unit RF calibration from factory VM.

DSPPOOL, Flash library, preset slots and module size limit retain their bounds. The RF startup burst must execute inside the existing guarded RAM code window. Its placement and alignment consume 32 bytes of the dynamic executable LLFX arena. Radio IRQ 29/45 run on CPU0 at priority 1, below TIMER5 at 2 and ALNK at 3. OFF masks both lines, stops the link and disables the baseband. No radio polling runs in OFF. CPU1 continues to run the existing DSP and ASRC jobs.

## Hardware acceptance

1. Cold-boot M9 with Bluetooth OFF. Check clean 48 kHz audio, both USB audio directions, USB MIDI/editor and ordinary USB update discovery. Record an OFF baseline at FIXED DMA16 and DMA8 with parameter edits, MIDI Clock and representative presets.
2. With the instrument quiet, enable Peripheral. Test Chocolate Plus (H) and a BLE-MIDI host. In Central, test a regular Chocolate in MIDI mode. Check Learn, scene CC, PC, LLFX MIDI IN/OUT and BIDIRECTIONAL MIDI including BLE Clock. Switch presets and scenes while connected. Turn the controller off and back on, test manual disconnect, then Forget and rescan.
3. At both fixed DMA sizes repeat with USB duplex, the USB editor, a MIDI burst and Wet Lane delay, Long CAB and NAM. Log max IRQ time, actual DMA size, run faults, missed CPU1 jobs, USB XRUNs and audible gaps. Include radio scan, connection, timeout, settings save and turning the radio OFF. A muted NOR save is an explicit setting operation. Assess uninterrupted streaming with settings held constant.
4. Verify a warm reset from an active session leaves Bluetooth OFF with USB available. Cold-boot after normal shutdown and check the remembered role, device and retry setting. If the panel reports missing RF calibration or radio failure, record the board revision and USB build ID. Compare against the OFF run before claiming any BLE latency budget.

Software validation covers BLE transport queues, sender timestamp wrap, overflow and the Chocolate advertisement fallback. The host model covers USB Audio, MIDI Router, Wet Lane, Long CAB and NAM admission. The actual Black Box radio, links and DMA timing with BLE active await hardware acceptance.
