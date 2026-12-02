# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the published image through panel pins, audio DMA and USB MIDI."""
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import wave

from midi_compumulator import service_frame


def hold(frame, button, duration):
    return dict(frame=frame, button=button, action="hold", duration=duration)


def check(frame, **state):
    return dict(frame=frame, expect=state)


def run(package, dma, root):
    switch_off = {"bt.mode": 0, "bt.failure": 0, "fm1_cpu1_on": 1}
    missing_trims = {"bt.mode": 0, "bt.failure": 1, "fm1_cpu1_on": 1, "fm1_cpu1_mb.rejected": 0}
    request = [58, 1, 0, 0, 0, 0, 0]
    extended = [58, 2, 0, 0, 0, 1, 0]
    runtime = [58, 2, 0, 0, 0, 2, 0]
    detail = [[58, 2, 0, 0, 0, i, 0] for i in range(3, 9)]
    scenario = {
        "events": [
            hold(1000, "home", 38000), check(41500, page=9),
            dict(frame=42300, encoder=2), check(50500, setup_group=2),
            hold(53000, "push", 2400), check(60000, page=16, **switch_off),
            hold(61000, "push", 2400), check(67500, page=16, **switch_off),
            hold(69000, "push", 2400), check(81000, page=16, **missing_trims),
            hold(83000, "home", 2000), hold(87800, "home", 2000), check(94000, page=16),
            hold(95000, "push", 2400), check(103000, page=16, **missing_trims),
            dict(frame=104000, midi=service_frame(0x48, request).hex()),
            dict(frame=107000, midi=service_frame(0x48, extended).hex()),
            dict(frame=110000, midi=service_frame(0x48, runtime).hex()),
            *[dict(frame=113000+2500*i, midi=service_frame(0x48, header).hex())
              for i, header in enumerate(detail)],
        ],
        "transitions": [dict(start=69000, end=81000, allow=["amp", "masked"])],
        "allow_dma_gap_frames": 32,
        "pcm": [dict(start=lo, end=hi, window=480, min_rms=1000)
                for lo, hi in [(4000, 69000), (81000, 130000)]],
    }
    script = root / "scenario.json"
    script.write_text(json.dumps(scenario))
    tone = b"".join(struct.pack("<hh", s, s) for s in
                    (round(2000 * math.sin(i * math.tau / 240)) for i in range(240)))
    with wave.open(str(root / "tone.wav"), "wb") as w:
        w.setparams((2, 2, 48000, 0, "NONE", ""))
        w.writeframes((tone * 542)[:4 * 130000])
    subprocess.run(["tools/compumulator.sh", "run", "--mode", "strict", "--firmware", str(package),
                    "--dma", str(dma), "--mhz", "396", "--input", str(root / "tone.wav"),
                    "--scenario", str(script), "--out", str(root / "out")], check=True)
    report = json.loads((root / "out/report.json").read_text())
    assert report["last_dma_frames"] == dma
    # The simulator's factory VM is empty. The query must return OFF, E01 and
    # the VM scan stage, with no stale RF operations or hardware register data.
    words = struct.pack("<14I", 0, 1, 16, *([0] * 11))
    reply = service_frame(0x49, [*request, 0, *words])
    full = service_frame(0x49, [*extended, 0, *words, 12, *bytes(20 * 4 - 1)])
    received = report["usb"]["midi_received"]
    assert received[:3] == [list(reply), list(full), list(service_frame(0x49, [*runtime, 0, *bytes(128)]))]
    assert len(received) == 3+len(detail)
    for frame, header, size in zip(received[3:], detail, (15,23,34,15,23,9)):
        bits = sum(byte << (7*i) for i, byte in enumerate(frame[1:-1]))
        body = (bits >> 48).to_bytes(4*size+9, "little")
        assert body[:8] == bytes([*header,0]) and (sum(body)&255)==255
        data = struct.unpack_from("<"+"I"*size, body, 8)
        if header[5]==4:
            assert data[0]==1 and data[1:3]==(0,0) and data[3]==data[4] and data[3]>=2
            assert data[13:15]==(dma,dma)
        elif header[5]>=5:
            assert not any(data), "spurious crash history after controlled VM refusal"
    print(f"PASS DMA{dma}: OFF entry, VM failure, audio recovery, panel re-entry and USB report")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="compute-ble-startup-") as directory:
        run(Path(sys.argv[1]), int(sys.argv[2]), Path(directory))
