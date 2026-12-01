# SPDX-License-Identifier: GPL-3.0-only
"""Compare the compiled LLFX running on COMPUMULATOR with NAMCore's reference."""
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import wave

ROOT = Path(__file__).resolve().parents[1]
GOLD = ROOT / "tests/fixtures/nam"
FIRMWARE = Path(sys.argv[1]).resolve()


def floats(path):
    return [v for v, in struct.iter_unpack("<f", path.read_bytes())]


def pcm(path):
    with wave.open(str(path)) as wav:
        assert wav.getparams()[:3] == (2, 3, 48000)
        data = wav.readframes(wav.getnframes())
    samples = [int.from_bytes(data[i:i+3], "little", signed=True) for i in range(0, len(data), 3)]
    assert samples[::2] == samples[1::2]
    return samples[::2]


def run(folder, module, dma, extra):
    script = folder / f"scenario-{dma}.json"
    script.write_text(json.dumps({"dma": dma, "overclock": "auto",
                                 "require_execution": [module.name], **extra}))
    out = folder / f"capture-{dma}"
    subprocess.run([ROOT/"tools/compumulator.sh", "run", "--mode", "strict", "--firmware", FIRMWARE,
                    "--module", module, "--input", folder/"di.wav", "--scenario", script, "--out", out], check=True)
    report = json.loads((out/"report.json").read_text())
    assert report["late_blocks"] == report["overwritten_blocks"] == report["masked_blocks"] == 0
    return out, report


def live_add(folder):
    # Install the production image in library flash while A1 remains empty.
    sys.path.insert(0, str(ROOT/"tools/compumulator"))
    from fixture import prepare, LIBRARY, PRESETS
    module = ROOT/"web/modules/pedal-effects-v1/NAM-DUAL.llfx"
    nor = prepare([], "minimal")
    end = PRESETS - LIBRARY
    nor[:end] = prepare([module], "minimal")[:end]
    (folder/"library.nor").write_bytes(nor)
    # LLFX ACTIVATE, token 01 02 03 04, factory ID, generation 1, serial slot 0.
    activate = "f00032210a0100400301040c20000000224d02390a0000000000003406f7"
    scenario = {"require_cpu1_jobs": True, "allow_dma_gap_frames": 320,
                "transitions": [{"start": 512, "end": 2048, "allow": ["amp"]}],
                "events": [{"frame": 32, "expect": {"fx_live.enabled": 0}},
                           {"frame": 512, "midi": activate},
                           {"frame": 8192, "expect": {"fx_live.enabled": 1, "clock_domain": 360,
                                                       "nam_lane.misses": 0}}]}
    script = folder/"activate.json"
    script.write_text(json.dumps(scenario))
    out = folder/"live-add"
    subprocess.run([ROOT/"tools/compumulator.sh", "run", "--mode", "strict", "--firmware", FIRMWARE,
                    "--nor", folder/"library.nor", "--input", folder/"di.wav", "--scenario", script,
                    "--out", out], check=True)
    report = json.loads((out/"report.json").read_text())
    if "cpu1_boot.ready" in report["after"]:
        for name in ("cpu1_boot.ready", "cpu1_before.ready", "cpu1_after.ready"):
            assert report["after"][name] == 1, name
        assert report["after"]["cpu1_after.barred"] == report["after"]["cpu1_trip.status"] == 0
    assert report["last_dma_frames"] == 8
    # NOR reads park the old route. All gaps must belong to that activation.
    end = 0
    for line in (out/"blocks.jsonl").read_text().splitlines():
        block = json.loads(line)
        start = block["end"] - block["frames"]
        if start > end:
            assert 512 <= end < start <= 2048
        end = block["end"]


audio = [round(x*2**23) for x in floats(GOLD/"input.f32")]
golden = floats(GOLD/"output.f32")
def main():
    folder = Path(tempfile.mkdtemp(prefix="nam-", dir=ROOT/"build"))
    bank = folder / "test-bank.llfx"
    subprocess.run(["node", ROOT/"tests/nam.mjs", bank], check=True)
    with wave.open(str(folder/"di.wav"), "wb") as w:
        w.setparams((1, 3, 48000, 0, "NONE", ""))
        w.writeframes(b"".join(x.to_bytes(3, "little", signed=True) for x in audio*3))
    for dma in (8, "minimal"):
        extra = {} if dma == "minimal" else {
            "mappings": [[21, 0, 0], [22, 0, 8], [23, 0, 1], [24, 0, 2]],
            "events": [{"frame": 3200, "cc": 21, "value": 127},
                       {"frame": 4650, "cc": 23, "value": 0},
                       {"frame": 5900, "cc": 24, "value": 0},
                       {"frame": 7100, "cc": 22, "value": 0},
                       {"frame": 8200, "expect": {"fx_live.enabled": 0}}]}
        out, report = run(folder, bank, dma, extra)
        assert report["before"]["fx_live.enabled"] == 1
        delay = report["last_dma_frames"] * 2 + 8
        y = pcm(out/"output.wav")
        error = sum((y[i+delay]/2**23-v)**2 for i, v in enumerate(golden))
        esr = 10*math.log10(error/sum(v*v for v in golden))
        assert esr < -85, esr
        print(f"DMA {dma}, {report['capture_clock_mhz']} MHz, {delay} codec frames, ESR {esr:.2f} dB")
        if dma == 8:
            for i in range(4200,4500):
                assert abs(y[i] - (2**20 + audio[(i-delay)%len(audio)])) < 8, "Model control"
            assert all(v == 2**20 for v in y[5400:5700]), "Input Gain"
            assert all(v == 0 for v in y[6600:6900]), "Output Level"
            assert y[8300:9000] == [audio[(i-delay+8)%len(audio)] for i in range(8300,9000)], "bypass PCM"
            blocks = [json.loads(line) for line in (out/"blocks.jsonl").read_text().splitlines()]
            def peak(a,b):
                return max(row["previous_irq_ticks"] for row in blocks if a < row["end"] < b)
            assert peak(8300,9000) < .15*peak(200,2800), "inference still running in bypass"
    live_add(folder)
    print(f"COMPUMULATOR reports: {folder}")


if __name__ == "__main__":
    main()
