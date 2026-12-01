# LLFX 1.4 controls

Set `abi_minor` to 4 in the module manifest. An optional `lcd_name` supplies the short display name in the package header. The manifest’s `name` identifies the effect in the catalog. Declare parameters in DSP order. The SDK assigns consecutive fields in a 16-byte control snapshot. A field stores an unsigned absolute value in 1–16 bits. By default the SDK uses the smallest width that can hold the declared maximum. Set `bits` explicitly to reserve range or to byte-align a frequently read control. The total must fit 128 bits, allowing up to 128 switches or eight full-width u16 controls.

```json
[
  {"name":"CHANNEL","min":0,"max":3,"default":0,"step":1,"choices":["CLEAN","BREAKUP","CRUNCH","LEAD"]},
  {"name":"STOMP","min":0,"max":1,"default":0,"step":1,"choices":["OFF","ON"]}
]
```

For this example use `llfx_bits(parameters, 0, 2)` and `llfx_bits(parameters, 2, 1)`. Bit zero is the low bit of byte zero. The packaged RITMIK AMP declares eight bits per field and reads each value directly by byte index. Keep each field’s index, meaning, offset and width stable for preset recall with the same module ID. Append new controls or allocate a new module ID for an incompatible layout.

## Package

The 64-byte LLFX header retains the parameter count at byte 32. A little-endian u32 at byte 64 gives the total choice-table length in bytes. Starting at byte 68 each parameter has one 24-byte descriptor. All multibyte integers are little-endian.

| Offset | Bytes | Meaning |
|---:|---:|---|
| 0 | 12 | Printable ASCII name, NUL-terminated |
| 12, 14, 16 | 2 each | Minimum, maximum, default |
| 18, 19 | 1 each | Step and unit (0 plain, 1 ms, 2 dry dB, 3 wet dB, 4 Tails, 5 signed semitones) |
| 20, 21 | 1 each | Bit offset and width within the snapshot |
| 22 | 2 | Choice table byte offset plus one, or zero for a numeric control |

The first bit offset is zero and each subsequent field starts at the end of the preceding one. The maximum and default must lie on the step grid starting at the minimum. Choice labels follow all descriptors in parameter order. Each named field supplies one fixed 12-byte printable ASCII, NUL-terminated record per selectable value in ascending order, up to 255 records. Pad with zeroes to the next 16-byte file boundary after the last label. Execution data starts at that boundary. Flag 0 uses the synchronous entry, flag 1 the wet entry and flag 2 the SPL1 descriptor and entries. CRC, entry offsets and execution rules follow the corresponding earlier profile. Wet worker reset remains at byte 16 after the control snapshot.

## Hosts

The M8 firmware advertises ABI 1.4 in bit 2 of the operation 9 capability flags. Bit 7 advertises paired Dry/Wet dB controls. Bit 0 of extension byte 3 advertises the Tails control. Bit 2 of that byte advertises the continuous pitch unit. Editor operation 36 pages four descriptors at a time and reports the number of choices in descriptor byte 21. Operation 39 takes the slot in the request header and a payload of live revision (u32), field index (u8) and first choice (u8). The reply contains up to eight consecutive 12-byte labels. All pages use the same revision. Direct edits and MIDI learn address each field independently. [Preset storage and MIDI mapping](../../docs/LLP.md)

Profile 3 adds units 6 (Sync), 7 (Retrig) and 8 (right Pedal Hold), with host-supplied labels. Native controls may follow Tails. A packed free time/rate field can declare a physical `display` curve. Units 9 and 10 point into the descriptor label area at one little-endian u16 per knob position (hundredths of Hz or whole ms). The editor receives the formatted readouts through the existing paged choice operation. These tables occupy two bytes per position and are read only for display. See the [clock API and foot gestures](README.md#native-clock-and-hold-port-profile-3).

## Synchronous sequence profile 4

An ABI 1.4 module with `factory_patterns` supplies four arrays of 16 signed semitone offsets (−24…+24). The SDK writes the 64 immutable bytes immediately after the executable text, before the optional container 2 micro preset section and the CRC. The synchronous entry receives the profile 3 clock and pedal fields at their original offsets, a contiguous 24-byte parameter snapshot at `LLFX_SEQUENCE_VALUES`, and the native pointer to the pattern bank at `LLFX_SEQUENCE_PATTERNS`. The packed descriptors use the same bit numbering. The native Sync control covers divisions 1…18. A Hz display with `sync_at_min` reserves position zero for SYNC. Capability bit 5 of extension byte 3 identifies this profile.

An optional final request byte of 1 enables presentation flags in operation 36. These editor slot replies keep the unit in bits 0…4. Bits 5, 6 and 7 indicate a hidden field, a read-only value and a semitone value biased by 24. A factory step reads back the currently played pattern's value. Editor action 22 copies all 16 factory steps to CUSTOM and selects it in one revision-checked edit.

### Chain input attack

On m8-env-01 and later, synchronous profile 3/4 modules with Retrig set to ON can read byte 23 (`LLFX_INPUT_ATTACK`). Values 1–16 identify the one-based sample position of an attack in this slice. A value of 255 means no attack. Older firmware supplies zero and the SDK helper falls back to local detection. The detector follows both guitar input channels before the gate and the first effect. Serial and parallel effects receive the same event.

Port profile 6 uses the profile 4 sequence snapshot and pattern pointer. The firmware advertises it in bit 7 of the fourth capability byte. PITSCHMASCHINE keeps the original parameter IDs for MIDI assignments and appends ALGORITHM and GLISS FALL on the wire. The panel and editor present each selector next to its related control.
