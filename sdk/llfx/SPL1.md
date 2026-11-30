# LLFX ABI 1.3 · synchronous head and asynchronous tail

SPL1 gives one effect instance two relocation-free native entries and a shared immutable resource. The CAB package uses the CPU0 head as soon as input arrives. A parameter can enable the CPU1 tail. The SDK and host transport implement this contract. A pedal needs a loader and scheduler advertising the new capability.

## Package layout

A package contains the 64-byte LLFX header, ABI 1.2 parameter records, a 16-byte SPL1 descriptor, native text, read-only constants and an IEEE CRC-32 over all preceding bytes, in that order. All multibyte fields use little-endian encoding. The size limit is 65,534 bytes. Unlisted header fields follow ABI 1.2.

| Header offset | Type | SPL1 value or meaning |
|---|---|---|
| 6, 35 | u8 each | ABI minor 3 and feature flag 2 |
| 20, 24 | u32, u16 | 48000 Hz, maximum CPU0 slice 16 stereo frames |
| 26, 38 | u16 each | Low and high words of the private CPU0 state size |
| 28, 30 | u16 each | Total native text length including alignment padding, CPU0 entry offset in text |
| 34, 36 | u8, u16 | Synchronous head scheduling (1), algorithmic latency (0) |
| 60, 61, 62 | u8, u8, u16 | Tail block size B (32, 64 or 128 frames), return delay D (2–8 blocks), descriptor size (16) |

| Descriptor offset | Type | Meaning |
|---|---|---|
| 0 | char[4] | SPL1 |
| 4 | u32 | Private CPU1 state bytes, allocated while enabled |
| 8, 10 | u16 each | Constant bytes, CPU1 entry offset in the same text region |
| 12, 13 | u8 each | Resource selector and tail-enable parameter indices |
| 14, 15 | u8 each | Phases per job (1–8), resource type (1 for LIR1) |

Validate the outer length, CRC, code bounds, both even/distinct entry offsets, state limits, distinct valid control indices, and aligned constant extent before binding. Text and constant lengths are multiples of four. The enable control has range 0–1, step 1, default 0. Both states are zero-initialized and 16-byte aligned. Code and resource data remain immutable through the last outstanding job. The head and tail call structures use the native 32-bit C calling convention. [Call structures](split.h)

## Audio timeline

1. Capture the effect's original interleaved signed 24-bit input when the tail is enabled. Call the head in place with the current small DMA slice. Pass the matching wet return slice in float PCM units, or a null pointer. The head performs the final sum, filtering and saturation.
2. Once input block *j* is complete, submit its tail with the same input, output, parameter snapshot, resource generation and private state for all phases. Submit consecutive disjoint phase ranges covering the half-open interval from zero to the declared phase count. The end of the final phase publishes the output. Serialize jobs for an instance. Preserve state between consecutive input blocks.
3. Play that output **only during block j+D**. Snapshot readiness at the playback boundary. On a missed deadline, use a null return for that entire block and increment a counter. Reset the next job if input was skipped or a partially executed job abandoned. Audio never waits. Hold buffers and state until worker completion, including when an instance is replaced.
4. Cabinet selection changes the immutable resource binding and resets both streams. Switching Long off discards pending returns, keeps the head running and releases tail state after its last job. Switching it on begins a new tail epoch. Reset on bypass discontinuity, stream restart and preset replacement. Resource replacement is published between blocks. Slot numbers remain stable for presets.

For CAB, B=128, D=4 and the IR tail starts at coefficient 512. Input sample zero contributes its first tail coefficient at output sample 512. No output FIFO delays the head.

## LIR1 shared impulse library

Each file holds one mono filter. CAB IR convolves the average of the left and right inputs once and sends its output to both channels. The slot is a stable library address (0–31 in the format). A module declares its selectable range in its resource parameter. CAB IR v4 and its WAV import and upload tools use slots 0–7. Factory cabinets occupy slots 0–5. A header of 40 bytes contains magic LIR1, u16 version 1, u16 slot, u32 total bytes, u32 sample rate 48000, u32 tap count (1–8192), and a 20-byte NUL-terminated printable ASCII name. Files end with little-endian IEEE CRC-32. Verify CRC and exact section lengths before publishing.

The payload starts with 32 float32 direct taps, zero padded. Next come `floor((min(taps,512)-1)/32)` small partitions and `max(0,ceil((taps-512)/128))` large ones. For a partition of B coefficients, zero pad to 2B and take the unnormalized forward FFT. Store a float32 scale followed by 2B signed little-endian int16 words. Words 0 and 1 hold the real DC and Nyquist bins. The remaining pairs hold the real and imaginary components of bins 1 through B−1. Multiply words by the scale to recover the spectrum. Direct taps have finite magnitude ≤16, and scales are finite and nonnegative (≤16). The module receives a four-byte aligned pointer to the validated header. Prepare and resolve assets in the foreground. [WAV importer](ir.py)

USB-MIDI capability operation 9 advertises SPL1 and LIR1 with bit 1 of its second payload byte. For installation, use existing BEGIN and WRITE operations, then **IR_PERSIST (11)** with the same transaction ID and total byte count. The two BEGIN route bytes are zero. Commit uses the slot from the validated resource header and changes only that library record. Repeating a successful commit with the same transaction is idempotent. The host uploader checks the capability before writing. [Transport](../../web/llfx.js)

The editor lists IRs with **IR_LIST (12)**. To remove an impulse, check bit 4 in the capability flags, then send **IR_REMOVE (14)** with offset zero and two little-endian u32 fields, the zero-based slot and the generation returned by IR_LIST. A stale generation cannot remove a replacement. Removing an empty slot succeeds. Removing the selected IR puts CAB IR in pass-through until a valid impulse is selected or installed.
