# Physical NOR dump

Install `m12-nor-dump-01`, close any USB Audio streams, then connect by USB MIDI in the editor. Under **Settings → Diagnostics**, choose **Dump NOR Flash**. Keep the tab open while both passes run. After verification, choose **Save verified BIN** to download the 1,048,576-byte file. The result includes the JEDEC ID and SHA-256. Device keys and calibration data are included in the BIN. Keep it local.

The USB service reports support in capability byte 6, bit 6. Opcode 61 uses the existing checksummed editor framing and a nonzero transaction token. Index 65535 opens a session. Indices 0–16383 read two consecutive passes of 8192 pages of 128 bytes, each from the physical SPI driver. The immediately previous index can be retried. Index 65534 closes the session. The command accepts no write payload. It is unavailable over BLE.

Opening the session drains the audio stream and waits for the worker. The foreground then runs only the dump handler. Flash writers, including the working-preset journal, cannot run between passes. Closing the session resumes the original audio mode. USB reset, disconnect, suspend or ten seconds without a successful request also release the session. Restart an interrupted dump from the beginning. The editor compares every byte, computes SHA-256 independently for both passes, and creates a local download only after successful verification and close.

## Software checks

From the repository root run:

```sh
cc -std=c11 -O2 tests/nor_dump.c -o /tmp/compute-nor-test
node tests/nor_dump.mjs /tmp/compute-nor-test
python tests/nor_dump_compumulator.py build/m12-nor-dump-01/*.fwsc /tmp/compute-nor-probe
```

The first test connects the production editor reader and firmware handler through an immutable 1 MiB model. The COMPUMULATOR probe checks physical package bytes, request ordering, retries and resumption of audio in the packaged firmware. Full transfer time, electrical disconnect and recovery on the physical pedal require hardware.
