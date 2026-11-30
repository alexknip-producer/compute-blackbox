"""Boot production pi32v2 binaries, exercise actual IRQs and compare repeat runs."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools/compumulator.sh"
sys.path.insert(0, str(ROOT / "tools/compumulator"))
import pcm

PACKAGE = Path(sys.argv[1])
FW = PACKAGE / next(
    p["file"]
    for p in json.loads((PACKAGE / "manifest.json").read_text())["packages"]
    if p["model"] == "BlackBox"
)
WET = ROOT / "tools/compumulator/scenarios/wet.json"
DELAY = ROOT / "build/modules/DIGITAL-DELAY-TEMPO.llfx"


def command(*args, status=0):
    rc = subprocess.run([str(TOOL), *map(str, args)]).returncode
    assert rc == status, (rc, args)


def run(folder, *args, status=0):
    command("run", "--firmware", FW, "--out", folder, *args, status=status)
    return json.loads((folder / "report.json").read_text())


def main():
    with tempfile.TemporaryDirectory(dir=ROOT / "build") as tmp:
        dest = Path(tmp)
        di = dest / "di.wav"
        pcm.wav(di, pcm.probe())
        args = ("--input", di, "--scenario", WET, "--module", DELAY)
        fast = run(dest / "fast", "--dma", 8, *args)
        assert fast["clock_mhz"] == fast["after"]["clock_actual_mhz"] == 360
        assert min(fast["instructions"]) > 0
        assert fast["last_dma_frames"] == 8 and fast["irqs"] == 1500
        assert fast["rx_address"] != fast["tx_address"] and fast["peak_pcm24"] > 1000
        assert fast["after"]["fm1_cpu1_mb.jobs"] > fast["before"]["fm1_cpu1_mb.jobs"]
        args = (*args, "--mode", "strict", "--dma", 16)
        ref = run(dest / "strict", *args)
        other = run(dest / "repeat", *args)
        assert ref == other
        assert (dest / "strict/blocks.jsonl").read_bytes() == (dest / "repeat/blocks.jsonl").read_bytes()
        assert ref["last_dma_frames"] == 16 and ref["irqs"] == 750 and ref["minimum_slack_us"] > 0
        assert ref["after"]["llp_edit.scene"] == 0
        command("compare", dest / "strict/report.json", dest / "repeat/report.json", "--exact-pcm")
        boost = run(dest / "boost", "--mhz", 396, *args)
        assert boost["after"]["clock_actual_mhz"] == 396 and boost["irqs"] == ref["irqs"]
        assert boost["output_sha256"] == ref["output_sha256"]
        assert boost["cpu0_irq_percent"] < ref["cpu0_irq_percent"]

        def wet_time(report):
            return next(
                row["sampled_us"] for row in report["profile"][1] if row["function"] == "LLFX/" + DELAY.name
            )

        assert wet_time(boost) < wet_time(ref)
        switch = run(
            dest / "clock",
            "--scenario",
            ROOT / "tools/compumulator/scenarios/overclock.json",
            "--module",
            ROOT / "build/modules/pedal-effects/polyharm.llfx",
            "--mode",
            "strict",
        )
        assert switch["before"]["clock_actual_mhz"] == switch["capture_clock_mhz"] == 396
        assert switch["after"]["clock_actual_mhz"] == switch["clock_mhz"] == 360
        assert [mhz for _, mhz in switch["pll2_transitions"]] == [396, 360]
        assert (
            switch["pll2_transitions"][0][0]
            < switch["capture_start_tick"]
            < switch["pll2_transitions"][1][0]
        )
        usb = run(dest / "usb", "--input", di, "--reamp", "--usb-capture", "--dma", 16, "--mhz", 396)
        assert usb["after"]["clock_actual_mhz"] == 396 and usb["rate"] == 48000
        assert usb["usb"]["out_packets"] == usb["usb"]["packets"] == 250
        assert usb["peak_pcm24"] > 1000 and usb["usb"]["out_packets"] > 0
        assert usb["usb"]["packets"] > 0 and (dest / "usb/usb.wav").is_file()
        # Actual PCM failure, with the neighboring IRQ/PC observations and WAV excerpt.
        bad = dest / "bad.json"
        bad.write_text(json.dumps({"pcm": [{"start": 64, "end": 512, "max_peak": 0}]}))
        fail = run(dest / "bad", "--input", di, "--scenario", bad, status=1)
        assert any(
            "peak" in d["reason"] and d["nearby_blocks"] and (dest / "bad" / d["wav"]).is_file()
            for d in fail["diagnostics"]
        )
    print(
        "PASS: pi32v2 DMA8/16, CPU1 wet, scene CC, strict repeatability, POLYHARM PLL2 396/360, EP4 reamp, PCM diagnostics"
    )


if __name__ == "__main__":
    main()
