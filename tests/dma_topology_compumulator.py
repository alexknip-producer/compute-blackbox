"""One-shot MINIMAL admission with a sounding input and a real protective upshift."""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import wave

from dma_admission_compumulator import MODULES, ROOT, RATE, command, status
from midi_compumulator import service_frame

DMA16, DMA8 = 5, 6  # active_mode indices in firmware/audio/mode.h


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("firmware", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    work = args.output.resolve()
    work.mkdir(parents=True, exist_ok=True)
    spec = work / "pressure.json"
    spec.write_text(json.dumps(dict(id="0x444d4101", version=1, name="PRESSURE",
                                    state_bytes=4, latency_frames=0, parameters=[
                                        dict(name="Stress", min=0, max=1, default=0, step=1)])))
    stress = spec.with_suffix(".llfx")
    subprocess.run(["python3", ROOT/"sdk/llfx/build.py", spec,
                    ROOT/"tests/fixtures/dma-admission/live-pressure.c", stress], check=True)
    source = work / "input.wav"
    with wave.open(str(source), "wb") as stream:
        stream.setparams((1, 2, RATE, 0, "NONE", ""))
        stream.writeframes(struct.pack("<hh", 4500, -4500) * (RATE * 3))

    comp, stretch = (MODULES/name for name in ("computressor.llfx", "STRECKWERK.llfx"))

    def run(name, events):
        scenario = work / (name + ".json")
        scenario.write_text(json.dumps(dict(dma="minimal", modules=[str(stress)],
            library_modules=[str(comp), str(stretch)], mappings=[[21, 0, 0]],
            events=events)))
        out = work/name
        # The synthetic overload and muted I2S handoffs are visible in strict mode.
        result = subprocess.run([ROOT/"tools/compumulator.sh", "run", "--mode", "strict",
            "--firmware", args.firmware.resolve(), "--input", source, "--scenario", scenario, "--out", out])
        report = json.loads((out/"report.json").read_bytes())
        assert result.returncode == 1 and not report["failure"]
        assert all(any(a <= item["frame"] < b for a,b in
                   [(10000, 32000), (50000, 54000), (74000, 81000), (216000, 219000)])
                   for item in report["diagnostics"]), report["diagnostics"]
        return report

    def editor(frame, op, index, payload=b""):
        body = struct.pack("<BIH", op, frame, index) + payload
        return dict(frame=frame, midi=service_frame(0x48, list(body)).hex())

    def check(frame, mode, pending):
        return dict(frame=frame, expect=dict(active_mode=mode, topology_check_pending=pending))

    # Obtain the real editor revision after the two installations.
    events = [dict(frame=10000,cc=21,value=127), dict(frame=32000,cc=21,value=0),
              check(45000, DMA16, 0), command(50000,7,1,comp), check(54000, DMA16, 1),
              command(74000,7,1,stretch), check(81000, DMA16, 1)]
    msg = run("get-revision", events+[editor(85000,35,0)])["usb"]["midi_received"][-1]
    wire = sum(x << (7*i) for i,x in enumerate(msg[1:-1])).to_bytes(256, "little")
    assert wire[6]==35 and wire[13]==0
    events += [editor(96000,38,17,wire[14:18]+bytes([1,2])), check(100000, DMA16, 1),
               command(120000,10,0), check(125000, DMA16, 1), check(215000, DMA16, 1), check(220000, DMA8, 0)]
    report = run("all-edits", events)
    assert list(map(status,report["usb"]["midi_received"])) == [0]*4
    states = [e["state"] for e in report["events"] if "state" in e]
    for event in report["events"]:
        for key, expected in event["event"].get("check", {}).items():
            assert event["state"][key] == expected, (event["frame"], key)
    assert len({s["topology_edited_at"] for s in states[1:5]}) == 4
    assert states[4]["topology_edited_at"] == states[5]["topology_edited_at"]
    starts = sum(report["after"][k]-v for k,v in report["before"].items() if k.endswith(".starts"))
    assert starts == 2 and report["last_dma_frames"] == 8
    # The strict report lists the first occurrence of each problem. Inspect
    # every block as well so an expected fault cannot hide a later regression.
    previous = dict(late=0, overwritten=0, masked=0, end=0)
    with (work/"all-edits"/"blocks.jsonl").open() as blocks:
        for block in map(json.loads, blocks):
            first = block["end"] - block["frames"]
            if not 10000 <= first < 32000:
                assert block["late"] == previous["late"]
                assert block["overwritten"] == previous["overwritten"]
                assert not any(key.endswith(".faults") for key in block["counter_changes"])
            if not (50000 <= first < 54000 or 74000 <= first < 81000):
                assert block["masked"] == previous["masked"]
            if not (10000 <= first < 32000 or 216000 <= first < 219000):
                assert block["amp"] and first == previous["end"]
            previous = block
    print("PASS protective DMA8→16, four structural edits, one delayed DMA16→8 on active PCM")


if __name__ == "__main__":
    main()
