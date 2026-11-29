"""Check the generated FWSC with an independent CRC implementation."""
from binascii import crc_hqx
from hashlib import sha256
from pathlib import Path
import json
import struct
import sys

out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("build")
build_id = "startup-diag" if out.name == "build" else out.name
manifest = json.loads((out / "manifest.json").read_text())
entry, = manifest["packages"]
assert manifest["label"] == f"COMPUTE 0.2.1 {build_id}" and entry["model"] == "BlackBox"
assert entry["file"] == f"COMPUTE-0.2.1-{build_id}-BlackBox.fwsc"
assert manifest["version"] == 70
raw = (out / entry["file"]).read_bytes()
assert len(raw) == entry["size"] and sha256(raw).hexdigest() == entry["sha256"]
markers = raw[47:960:48]
product = bytes(b - i - 1 for i, b in enumerate(markers) if b != 0x7d)
assert product == entry["product"].encode() == b"BlackBox_970"
logical = b"".join(raw[i:i+47] for i in range(0, 960, 48)) + raw[960:]


def decode(data, key=0xffff):
    dest = bytearray(data)
    for i in range(len(dest)):
        dest[i] ^= key & 255
        key = ((key << 1) ^ (0x1021 if key & 0x8000 else 0)) & 0xffff
    return bytes(dest)


header = decode(logical[:64])
hcrc, tcrc, length, count = struct.unpack_from("<HHIH", header)
assert length == len(logical) and count == 2 and header[16:22] == b"AC791N"
assert crc_hqx(header[2:], 0) == hcrc and crc_hqx(logical[64:224], 0) == tcrc
payloads = {}
end = 0x400
for i in range(count):
    rec = decode(logical[64+80*i:144+80*i])
    kind, index, crc, _, off, length, aligned = struct.unpack_from("<HHHHIII", rec)
    assert index == i and off >= end and off % 256 == 0 and aligned == (length + 31) & ~31
    end = off + length
    data = logical[off:end]
    assert len(data) == length and crc_hqx(data, 0) == crc
    payloads[kind, rec[64:].rstrip(b'\0')] = data

assert payloads[100, b"ota.bin"] == (out / "ota.bin").read_bytes()
flash = payloads[0, b"flash.bin"]
assert len(flash) == 0xa3000
app = (out / "COMPUTE-0.2.1.bin").read_bytes()
assert b"COMPUTE 0.2.1" in app and build_id.encode() + b"\0" in app and b"OP-PRODUCT:" + product in app
area = flash[0x4000:]
plain = b"".join(decode(area[i:i+32], 0x980f ^ (i >> 2)) for i in range(0, len(area), 32))
assert plain[0x120:0x120+len(app)] == app
assert plain[0x120+len(app):0x120+0x9d740] == b'\xff' * (0x9d740-len(app))
assert crc_hqx(plain[2:32], 0) == int.from_bytes(plain[:2], "little")
print("PASS: manifest, identity, UFW CRCs, app bytes/slot, embedded RAM loader")
