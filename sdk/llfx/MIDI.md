# LLFX MIDI I/O

Packed LLFX ABI 1.4 modules can opt in to MIDI receive and send. Existing process signatures, parameter layouts and LLP records are unchanged. Firmware with this extension advertises bit 6 in capability byte 4 of the slot-count reply. Older firmware rejects the MIDI metadata before loading native code.

## Manifest

```json
{
  "abi_minor": 4,
  "midi_in": {
    "sources": ["usb", "llfx"],
    "channels": 65535,
    "types": ["note", "cc", "bend"],
    "bus": 1
  },
  "midi_out": true
}
```

- Omit `midi_in` to skip input. An empty object receives USB and BLE, all channels and all types. `channels` is a 16-bit mask with bit 0 for channel 1. It applies only to channel messages.
- Input types are `note`, `poly_pressure`, `cc`, `pc`, `channel_pressure`, `bend`, `common`, `realtime` and `sysex`.
- `sources` accepts `usb`, `ble`, `system` and `llfx`. To receive from LLFX, subscribe to `llfx` and select a bus from 1 to 15. Bus 0 disables internal input.
- `midi_out` defaults to false. Send to `LLFX_MIDI_USB`, `LLFX_MIDI_BLE` or `LLFX_MIDI_BUS + bus`. USB uses virtual cable 0. BLE is reserved for a future transport.
- SPL1 receives MIDI in the CPU0 head by default. Set `"midi_split_tail": true` to use the CPU1 tail instead. Read the input only on the first phase (`job->begin == 0`). Audio routing and LLFX slot order are independent of MIDI routing.

The packager sets bit 2 in LMD1 byte 9 and writes seven bytes after the stable coordinate tables and before any module migration records. The record contains flags (IN, OUT and SPL1 tail in bits 0–2), source mask, bus, a little-endian 16-bit channel mask and a little-endian 16-bit type mask in the order above. The existing metadata CRC includes the record.

## Processing

```c
#include "midi.h"

static void forward_midi(const uint8_t *parameters)
{
    LlfxMidiBlock *m = llfx_midi(parameters);
    if (!m) return;
    for (unsigned i = 0; i < m->count; ++i) {
        const LlfxMidiEvent *event = &m->input[i];
        llfx_midi_send(m, LLFX_MIDI_BUS + 1, llfx_midi_offset(m, event),
                       event->bytes, event->length);
    }
}
```

Call `llfx_midi()` only from a module built with MIDI metadata. Its pointer is valid during the call, or for the current SPL1 job across its phases. It can be null during profiling, detached tails and callbacks outside the selected profile. Treat input and timing fields as read-only. Source and port identify the origin. For LLFX events, port identifies the runtime instance for the lifetime of the graph.

`frame` is a wrapping 32-bit timestamp in native 48 kHz audio frames. USB timestamps reflect when the device received the complete message, with USB poll and DMA granularity. `llfx_midi_offset()` locates an event within the current DSP block. Late events start at offset zero. A module can apply changes at the returned sample offset. Events forwarded on a bus are queued for a later eligible block. An output offset does not schedule physical USB transmission at that sample. Physical delivery also depends on foreground service and the receiving transport.

The per-call budget is four input and four output messages. Messages are complete MIDI 1.0 status and data bytes, including both delimiters for SysEx. Musical SysEx has a 32-byte total limit. Editor, firmware update and boot traffic stays on the service protocol. A zero return from `llfx_midi_send()` means the output could not be staged. Even when staged, output is committed only for DSP jobs accepted by the host. A physical port may be disconnected or busy.

Each set bit in `reset` indicates which source's held-note and MIDI controller state should be released or reset before processing new events. The host can issue a reset when the graph changes, after an overrun or on transport loss. The module owns its synthesizer state. The router sends All Sound Off on channels that emitted notes when it detects output loss or reconnects after transport loss.

## Transport and Clock

Global Settings selects USB, Internal or the reserved BLE input for Clock. The preset's MIDI BPM option still controls whether the selected external clock drives tempo. USB preset/scene control and MIDI Learn keep their existing behavior. MIDI Thru defaults to off. With two connected transports it forwards channel voice and musical SysEx between ports. System timing/transport messages forward only from the selected external Clock source. Internal routes suppress revisits to any producer in an event's ancestry. Physical voice/SysEx echoes matching a recent send on the same port within 6 ms are suppressed once.

A future transport binds a foreground send callback with `midi_register()`, calls `midi_ingest()` with complete messages and local frame/millisecond timestamps, and signals link loss with `midi_disconnect()`. The router and the DSP job interfaces stay the same. See the [packed test modules](../../tests/fixtures/midi/) for CPU0, wet and SPL1 examples.

Run `make midi-emu-test` with the firmware toolchain and COMPUMULATOR dependencies installed to exercise musical USB MIDI and the editor on DMA8 and DMA16.

## Managed monophonic output

A synchronous ABI 1.4 module may declare `"midi_out": true, "midi_voice": true`. Operation 9 advertises the voice service in bit 7 of capability byte 4. MIDI metadata flag bit 3 selects the extended block. Earlier loaders reject this flag. Existing MIDI modules retain the original block prefix and message semantics.

Set `block->desired` to the latest monophonic voice. Ports are a USB/BLE bit mask, channel is zero-based, bend uses the 14-bit wire value with 8192 at centre, and velocity zero releases the note. Change the strike counter to rearticulate the same key. The host owns delivery, retry and cleanup independently on each port. A busy port retains a single current target. The foreground sends individual Note Offs, restores bend and catches up after reconnection. `delivered[2]` identifies the notes accepted by each local transport. `connected` reports available ports, `slot` is the current zero-based slot, and `voice_reset` invalidates module gesture state after a lifecycle change. Use a separate MIDI channel for sources which need independent bends, as required by MIDI 1.0.

Preset control uses the same receive channel on USB and BLE. Program Change 0–39 selects preset 00–39. New presets use CC16 for scenes A–D with values 0–3. Existing presets use their stored Scene CC. See [LLP MIDI controls](../../docs/LLP.md#midi).
