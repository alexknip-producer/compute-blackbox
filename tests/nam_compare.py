# SPDX-License-Identifier: GPL-3.0-only
"""Compare the released factory captures across fixed DMA/clock combinations."""
import json
import subprocess
import sys
import tempfile
import wave
from pathlib import Path
from nam import GOLD, ROOT, floats, pcm


def capture(directory, firmware, module, dma, mhz, dual):
    path = directory / f"{module.stem}-{dma}-{mhz}"
    script = path.with_suffix(".json")
    # Apply the clock on preset recall before engaging either module. Confirm
    # actual clock and scene in the firmware, including the stock-clock case.
    scenario = {"dma": dma, "overclock": "on" if mhz == 396 else "off",
                "scenes": [0, 1, 1, 1], "require_execution": [module.name],
                "require_cpu1_jobs": dual,
                "events": [{"frame": 128, "scene": 1},
                           {"frame": 1024, "expect": {"fx_live.enabled": 1, "clock_domain": mhz}}]}
    script.write_text(json.dumps(scenario))
    result = subprocess.run([ROOT/"tools/compumulator.sh", "run", "--mode", "strict",
                             "--firmware", firmware, "--module", module, "--input", directory/"di.wav",
                             "--scenario", script, "--out", path])
    report = json.loads((path/"report.json").read_text())
    if dual:
        result.check_returncode()
        assert report["after"]["nam_lane.misses"] == 0
    assert report["capture_clock_mhz"] == mhz and report["last_dma_frames"] == dma
    print(f"{module.stem} DMA{dma} {mhz} MHz: CPU0 IRQ {report['cpu0_irq_percent']:.1f}%, "
          f"CPU1 outside dispatcher {report['cpu1_outside_dispatcher_percent']:.1f}%, "
          f"late {report['late_blocks']}, diagnostics {len(report['diagnostics'])}", flush=True)
    return pcm(path/"output.wav"), report


def main():
    directory = Path(tempfile.mkdtemp(prefix="nam-compare-", dir=ROOT/"build"))
    firmware = Path(sys.argv[1]).resolve()
    print(directory, flush=True)
    samples = [round(x*2**23) for x in floats(GOLD/"input.f32")]
    with wave.open(str(directory/"di.wav"), "wb") as w:
        w.setparams((1, 3, 48000, 0, "NONE", ""))
        w.writeframes(bytes(1536*3) + b"".join(v.to_bytes(3, "little", signed=True) for v in samples))
    for dma in (8, 16):
        for mhz in (360, 396):
            old, report = capture(directory, firmware, ROOT/"archive/nam-legacy/NAM.llfx", dma, mhz, False)
            new, _ = capture(directory, firmware, ROOT/"web/modules/pedal-effects-v1/NAM-DUAL.llfx",
                             dma, mhz, True)
            if not report["diagnostics"]:
                assert new[1536+8:] == old[1536:-8], "PCM mismatch after aligning the layer pipeline"


if __name__ == "__main__":
    main()
