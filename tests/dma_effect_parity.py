"""Compare the two changed LLFX binaries on identical DI, edits and tail input."""

import argparse
import ctypes as C
from pathlib import Path
import struct
import tempfile
import wave

from dma_recovery_matrix import MODULES, PARAMS
from pi32_model import translate


def render(image, source, edits, frames, work):
    data = image.read_bytes()
    size, code, entry = struct.unpack_from("<HHH", data, 26)
    size += data[38] << 16 | data[39] << 24
    offset = (68 + 24 * data[32] + int.from_bytes(data[64:68], "little") + 15) & ~15
    wide = bool(data[4] & 64)
    port = 76 if wide else 16
    work.mkdir()
    model = translate(data[offset : offset + code], entry, work, size, port, frames)
    state = (C.c_uint8 * size)()
    controls = (C.c_uint8 * port)()
    fields = [data[68 + i * 24 : 92 + i * 24] for i in range(data[32])]
    result = bytearray()
    for part, changes in enumerate(edits):
        bits = 0
        for field in fields:
            name = field[:12].split(b"\0")[0].decode()
            value = changes.get(name, int.from_bytes(field[16:18], "little"))
            bits |= value << field[20]
        prefix = 44 if wide else 0
        controls[prefix:] = bits.to_bytes(port - prefix, "little")
        for i in range(0, len(source), frames):
            samples = source[i : i + frames] if part < len(edits) - 1 else [0] * frames
            block = (C.c_int32 * (frames * 2))(
                *(v for x in samples for v in (x * 256, x * 128))
            )
            model.process(state, controls, block, frames)
            result.extend(bytes(block))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("di", type=Path)
    args = parser.parse_args()
    with wave.open(str(args.di), "rb") as wav:
        assert wav.getparams()[:3] == (1, 2, 48000)
        n = wav.getnframes() // 16 * 16
        source = struct.unpack(f"<{n}h", wav.readframes(n))
    with tempfile.TemporaryDirectory() as work:
        for name, changes in (
            ("organoid", {"AGC": 1, "16'": 70, "8'": 50}),
            ("nebelmaschine", {"DENSITY": 33, "FREEZE": 1, "HOLD": 1}),
        ):
            edits = [PARAMS[name], {**PARAMS[name], **changes}, PARAMS[name]]
            for frames in (8, 16):
                outputs = [
                    render(
                        path / (name + ".llfx"),
                        source,
                        edits,
                        frames,
                        Path(work) / f"{name}-{frames}-{i}",
                    )
                    for i, path in enumerate((args.baseline, MODULES))
                ]
                assert any(outputs[0]) and outputs[0] == outputs[1], (name, frames)
                print(
                    f"PASS {name} DMA{frames}: {len(outputs[0])//8} identical stereo frames"
                )


if __name__ == "__main__":
    main()
