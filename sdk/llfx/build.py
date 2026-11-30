"""Build a relocation-free pi32v2 LLFX package with the pinned JieLi compiler."""
import argparse
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib


def label(value, width):
    raw = value.encode("ascii")
    if not 0 < len(raw) < width or any(b < 32 or b > 126 for b in raw):
        raise ValueError(f"invalid display label {value!r}")
    return raw.ljust(width, b"\0")


def native_text(elf):
    if elf[:7] != b"\x7fELF\x01\x01\x01" or struct.unpack_from("<HH", elf, 16) != (1, 0xf1):
        raise ValueError("expected a pi32v2 relocatable object")
    shoff, = struct.unpack_from("<I", elf, 32)
    stride, count, _ = struct.unpack_from("<HHH", elf, 46)
    sections = [struct.unpack_from("<10I", elf, shoff + i*stride) for i in range(count)]
    allocated = [i for i, s in enumerate(sections) if s[2] & 2 and s[5]]
    if len(allocated) != 1 or any(s[1] in (4, 9) and s[5] for s in sections):
        raise ValueError("ABI 1 requires one code section, no imports, data sections or relocations")
    index, = allocated
    code = sections[index]
    if code[1] != 1 or code[2] != 6 or code[8] > 16:
        raise ValueError("unsupported text flags or alignment")
    symbols, = [s for s in sections if s[1] == 2]
    strings = sections[symbols[6]][4]
    for at in range(symbols[4], symbols[4] + symbols[5], symbols[9]):
        name, entry, size, info, _, section = struct.unpack_from("<IIIBBH", elf, at)
        if elf.startswith(b"llfx_process\0", strings + name) and section == index and info == 0x12:
            if entry % 2 or not size or entry + size > code[5]:
                raise ValueError("invalid process symbol")
            return elf[code[4]:code[4]+code[5]], entry
    raise ValueError("missing public llfx_process entry")


def build(module, source, output, defines, version):
    spec = json.loads(module.read_text())
    rate = spec.get("sample_rate", 48000)
    if rate not in (48000, 96000):
        raise ValueError("unsupported LLFX build rate")
    tc = Path(os.environ.get("JIELI_TOOLCHAIN", Path.home() / ".jieli/toolchain"))
    wet = spec.get("async_wet")
    if wet is not None:
        if (spec.get("abi_minor") != 2 or wet["block_frames"] not in (32, 64, 128) or
                wet["return_blocks"] != 2 or not 1 <= wet["tail_quiet_ms"] <= 65535):
            raise ValueError("unsupported wet block, return latency or silence window")
        defines = [*defines, f"LLFX_WET_FRAMES={wet['block_frames']}"]
    with tempfile.TemporaryDirectory() as tmp:
        obj = Path(tmp) / "module.o"
        subprocess.run([tc / "pi32v2/bin/clang", "-target", "pi32v2", "-mcpu=r3", "-mfprev1",
                        "-Os", "-ffreestanding", "-fno-builtin", "-Wall", "-Werror",
                        "-I", Path(__file__).parent, *["-D" + d for d in defines],
                        f"-DLLFX_SAMPLE_RATE={rate}", "-c", source, "-o", obj], check=True)
        code, entry = native_text(obj.read_bytes())

    minor = spec.get("abi_minor", 1)
    if minor not in (1, 2):
        raise ValueError("unsupported ABI minor")
    params = bytearray()
    for param in spec["parameters"]:
        lo, hi, initial, step = [param[k] for k in ("min", "max", "default", "step")]
        if not (0 <= lo <= initial <= hi <= (65535 if minor == 2 else 255) and 0 < step <= 255
                and (hi-lo) % step == 0 and (initial-lo) % step == 0):
            raise ValueError("invalid parameter range")
        if minor == 2:
            unit = {"": 0, "ms": 1}[param.get("unit", "")]
            params.extend(label(param["name"], 8) + struct.pack("<3H2B", lo, hi, initial, step, unit))
        else:
            params.extend(label(param["name"], 12) + bytes((lo, hi, initial, step)))
    total = 64 + len(params) + len(code) + 4
    ident = int(spec["id"], 0)
    version = spec["version"] if version is None else version
    if (total > 65534 or len(params) > 8*16 or not ident or not version or
            not 0 <= spec["state_bytes"] <= (0x3e000 if minor == 2 else 4800) or not code or len(code) % 2):
        raise ValueError("module exceeds ABI limits or has invalid identity")
    display = label(spec["name"], 20)
    if spec.get("category"):
        name_end = display.index(0) + 1
        display = display[:name_end] + label(spec["category"], 20-name_end)
    header = struct.pack("<4s4B4I4H4B2H20s4x", b"LLFX", 1, 1, minor, 1,
                         total, ident, version, rate, 16, spec["state_bytes"] & 65535, len(code), entry,
                         len(params)//16, 1, 1, 0, spec["latency_frames"], spec["state_bytes"] >> 16, display)
    if wet is not None:
        header = bytearray(header)
        header[35] = 1
        struct.pack_into("<BBH", header, 60, wet["block_frames"], wet["return_blocks"], wet["tail_quiet_ms"])
    payload = header + params + code
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(payload + struct.pack("<I", zlib.crc32(payload)))


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("metadata", type=Path)
    cli.add_argument("source", type=Path)
    cli.add_argument("output", type=Path)
    cli.add_argument("-D", action="append", default=[], dest="defines", metavar="NAME=VALUE")
    cli.add_argument("--version", type=int)
    a = cli.parse_args()
    build(a.metadata, a.source, a.output, a.defines, a.version)
