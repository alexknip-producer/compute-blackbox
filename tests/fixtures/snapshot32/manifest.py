# SPDX-License-Identifier: GPL-3.0-only
"""247 fully occupied native bits and 226 descriptors in a 32-byte snapshot."""
import json

params = []
stable = {}
for i in range(226):
    width = 1 if i < 223 else 8
    name = f"CTRL{i:03}"
    params.append({"name": name, "min": 0, "max": (1 << width) - 1, "default": 0, "step": 1})
    # Reversed flags stress the distinction between descriptor index and
    # stable coordinate. Leave nine reserved bits before the last field.
    stable[name] = (222-i if i < 223 else 223+8*(i-223)+9*(i==225), width)
assert sum(width for _, width in stable.values()) == 247

print(json.dumps({
    "id": "0x32504E53", "version": 1, "name": "SNAPSHOT32",
    "category": "SFX", "abi_minor": 4, "snapshot_bytes": 32, "state_bytes": 0,
    "latency_frames": 0, "parameters": params,
    "metadata": {"stable": stable, "order": list(reversed(stable))},
    "micro_presets": [{"name": "Full scale", "values": [p["max"] for p in params]}],
}))
