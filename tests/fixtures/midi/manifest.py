# SPDX-License-Identifier: GPL-3.0-only
import json
from pathlib import Path
import sys

kind = ("source", "sink", "wet", "split").index(sys.argv[1])
m = {
    "id": f"0x{0x4d494430 + kind:08x}", "version": 1, "name": f"MIDI {sys.argv[1].upper()}",
    "abi_minor": 4, "state_bytes": 4, "latency_frames": 0,
    "midi_in": {"sources": ["llfx"] if kind == 1 else ["usb"], "channels": 1, "bus": 1 if kind == 1 else 0},
    "midi_out": True,
    "parameters": [{"name": "USB", "min": 0, "max": 1, "default": int(kind != 0), "step": 1}],
}
if kind == 2:
    m["async_wet"] = {"block_frames": 32, "return_blocks": 2, "tail_quiet_ms": 100}
if kind == 3:
    m["midi_split_tail"] = True
    m["parameters"] += [{"name": "Long", "min": 0, "max": 1, "default": 0, "step": 1}]
    m["split"] = {"tail": str(Path(__file__).with_name("probe.c").resolve()), "state_bytes": 4, "block_frames": 32, "return_blocks": 2,
                  "phases": 2, "resource": "LIR1", "resource_control": 0, "enable_control": 1}
Path(sys.argv[2]).write_text(json.dumps(m))
