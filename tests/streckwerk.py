"""Exercise STRECKWERK DSP and the published package."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
MODULE = ROOT / "modules/pedal-effects/streckwerk"


def check(path):
    spec = json.loads((MODULE / "module.json").read_text())
    layout = json.loads((MODULE / "module.ui.json").read_text())
    params = spec["parameters"]
    data = path.read_bytes()
    assert data[:4] == b"LLFX" and data[4] & 192 == 192 and data[6] == 4
    assert data[32:36] == bytes((len(params), 3, 129, 0))
    assert struct.unpack_from("<H", data, 26)[0] == spec["state_bytes"]
    assert struct.unpack_from("<H", data, 36)[0] == 0
    assert struct.unpack_from("<I", data, len(data) - 4)[0] == zlib.crc32(data[:-4])
    assert [n for s in layout["sections"] for n in s["fields"]] == [p["name"] for p in params]
    with tempfile.TemporaryDirectory() as temp:
        temp = Path(temp)
        lines = ["static const struct { unsigned bit,width,min,max,initial; } controls[] = {"]
        for p in params:
            name = p["name"]
            bit, width = spec["metadata"]["stable"][name]
            lines.append(f"    {{{bit}, {width}, {p['min']}, {p['max']}, {p['default']}}},")
        lines.append("};")
        for i, p in enumerate(params):
            lines.append(f"#define F_{p['name'].replace(' ', '_')} {i}")
        lines.append(f"#define CONTROL_COUNT {len(params)}")
        (temp / "streckwerk-controls.h").write_text("\n".join(lines) + "\n")
        subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                        "-ffp-contract=off", "-fsanitize=undefined,float-cast-overflow",
                        "-fno-sanitize-recover=all", "-DLLFX_SAMPLE_RATE=48000",
                        "-DLLFX_SNAPSHOT_BYTES=32", "-DLLFX_HEADROOM=1",
                        "-I", ROOT / "sdk/llfx", "-I", temp,
                        ROOT / "tests/streckwerk.c", "-o", temp / "test", "-lm"], check=True)
        subprocess.run([temp / "test"], check=True)
    print(f"{spec['state_bytes']} B state, {struct.unpack_from('<H', data, 28)[0]} B text, "
          f"{len(data)} B package, SHA-256 {hashlib.sha256(data).hexdigest()}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("module", type=Path)
    check(parser.parse_args().module)
