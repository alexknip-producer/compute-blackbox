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
    journal = "m9-ble-08" in package.name
    detail = [[58, 2, 0, 0, 0, i, 0] for i in range(3, 10 if journal else 9)]
    if journal: detail.append([58, 2, 0, 0, 0, 24, 0])
    scenario = {
        "events": [
            hold(1000, "home", 38000), check(41500, page=9),
            dict(frame=42300, encoder=2), check(50500, setup_group=2),
            hold(53000, "push", 2400), check(60000, page=16, **switch_off),
            dict(frame=61000, encoder=1), hold(68000, "push", 2400),
            check(75000, page=12, llp_value=0, **{"bt.settings.role": 1}),
            dict(frame=76000, encoder=1),
            check(82000, page=12, llp_value=1, **{"bt.settings.role": 1, **switch_off}),
            hold(83000, "push", 2400),
            check(92000, page=16, **{"bt.settings.role": 2, "bt.menu": 1, **switch_off}),
            hold(94000, "push", 2400), dict(frame=101000, encoder=-1),
            check(107000, page=12, llp_value=0, **{"bt.settings.role": 2}),
            hold(108000, "home", 2000), hold(112800, "home", 2000),
            check(120000, page=16, **{"bt.settings.role": 2, "bt.menu": 1}),
            dict(frame=121000, encoder=1), hold(128000, "push", 2400),
            check(136000, page=16, **{"bt.section": 1, **switch_off}),
            dict(frame=137000, encoder=-1), hold(144000, "push", 2400),
            check(152000, page=16, **{"bt.section": 0, "bt.menu": 2}),
            dict(frame=153000, encoder=1), hold(160000, "push", 2400),
            check(168000, page=16, **{"bt.section": 2, **switch_off}),
            hold(169000, "push", 2400), check(177000, page=16, **{"bt.section": 2, **switch_off}),
            hold(178000, "home", 2000), hold(182800, "home", 2000),
            check(190000, page=16, **{"bt.section": 0, "bt.menu": 3}),
            dict(frame=191000, encoder=2), hold(198000, "push", 2400),
            check(210000, page=16, **{"bt.section": 0, "bt.menu": 0, **missing_trims}),
            dict(frame=211000, midi=service_frame(0x48, request).hex()),
            dict(frame=214000, midi=service_frame(0x48, extended).hex()),
            dict(frame=217000, midi=service_frame(0x48, runtime).hex()),
            *[dict(frame=220000+2100*i, midi=service_frame(0x48, header).hex())
              for i, header in enumerate(detail)],
        ],
        "transitions": [dict(start=83000,end=92000,allow=["amp","masked"]),
                        dict(start=198000,end=210000,allow=["amp","masked"])],
        "allow_dma_gap_frames": 32,
        "pcm": [dict(start=lo, end=hi, window=480, min_rms=1000)
                for lo, hi in [(4000, 83000), (92000, 198000), (210000, 236000)]],
    }
    script = root / "scenario.json"
    script.write_text(json.dumps(scenario))
    tone = b"".join(struct.pack("<hh", s, s) for s in
                    (round(2000 * math.sin(i * math.tau / 240)) for i in range(240)))
    with wave.open(str(root / "tone.wav"), "wb") as w:
        w.setparams((2, 2, 48000, 0, "NONE", ""))
        w.writeframes((tone * 984)[:4 * 236000])
    subprocess.run(["tools/compumulator.sh", "run", "--mode", "strict", "--firmware", str(package),
                    "--dma", str(dma), "--mhz", "396", "--input", str(root / "tone.wav"),
                    "--scenario", str(script), "--out", str(root / "out")], check=True)
    report = json.loads((root / "out/report.json").read_text())
    assert report["last_dma_frames"] == dma
    # The simulator's factory VM is empty. The query must return OFF, E01 and
    # the VM scan stage, with no stale RF operations or hardware register data.
    words = struct.pack("<14I", 0, 1, 16, *([0] * 11))
    reply = service_frame(0x49, [*request, 0, *words])
    full = service_frame(0x49, [*extended, 0, *words, 28 if journal else 12, *bytes(20 * 4 - 1)])
    received = report["usb"]["midi_received"]
    assert received[:3] == [list(reply), list(full), list(service_frame(0x49, [*runtime, 0, *bytes(128)]))]
    assert len(received) == 3+len(detail)
    for frame, header, size in zip(received[3:], detail, (15,23,34,15,23,9,8,33)):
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
