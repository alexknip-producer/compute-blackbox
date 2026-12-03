"""Run strict packaged-firmware tests. Pass the built firmware .fwsc and empty output directory."""
import argparse
import concurrent.futures
import json
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
MODULE = ROOT / "build/modules/pedal-effects/zerfallmaschine.llfx"
KENTAUR = ROOT / "web/modules/pedal-effects-v1/KENTAUR.llfx"
MODES = ("subtract", "decode", "resynth", "dissolve", "inverse")


def cases():
    for m, mode in enumerate(MODES):
        for r in range(4):
            yield f"{mode}-{128 << r}-dma8", 8, {"MODE": m, "#2": r}, None
    for b, bands in enumerate((20, 32, 48)):
        for sub, route in enumerate(("add", "sub")):
            yield f"band-{bands}-{route}-dma8", 8, {"MODE": 5, "#10": b, "RECONSTRUCT": sub}, None
    for dma in (16, 32, 64, 128, "minimal"):
        yield f"subtract-256-dma{dma}", dma, {"MODE": 0}, None
        yield f"band-48-sub-dma{dma}", dma, {"MODE": 5, "#10": 2, "RECONSTRUCT": 1}, None
    for m in (0, 5):
        for parallel in (False, True):
            yield f"scene-mode{m}-parallel{int(parallel)}", 8, {"MODE": m}, parallel
    yield "duplicate-refused", 8, {"MODE": 2, "#2": 3}, "duplicate"
    yield "mode-edit", 8, {"MODE": 0}, "switch"
    yield "bypass-reference", 8, {"MODE": 0}, "bypass"


def run(entry, firmware, out):
    name, dma, params, parallel = entry
    paths = [MODULE]
    scenario = {"parameters": {"0": params}, "dma": dma}
    if parallel == "bypass":
        scenario["scenes"] = [0]*4
    else:
        scenario["require_execution"] = [MODULE.name]
        scenario["events"] = [{"frame": 11000, "expect": {"fx_live.enabled": 1}}]
    if parallel == "duplicate":
        paths.append(MODULE)
        # Instance limits include bypassed slots. An inadmissible preset
        # must leave an initially empty graph playing even after scene change.
        scenario.pop("require_execution")
        scenario.update(scenes=[1, 3, 1, 1], events=[
            {"frame": 1000, "expect": {"fx_live.enabled": 0}},
            {"frame": 3000, "scene": 1},
            {"frame": 8000, "expect": {"fx_live.enabled": 0}}])
    if parallel == "switch":
        scenario.update(mappings=[[24, 0, 0, "stable"]], events=[
            {"frame": 1500, "cc": 24, "value": 127},
            {"frame": 3500, "expect": {"fx_live.enabled": 1}},
            {"frame": 5000, "cc": 24, "value": 51},
            {"frame": 9500, "expect": {"fx_live.enabled": 1}}])
    if type(parallel) is bool:
        paths.append(KENTAUR)
        scenario.update(parallel=parallel, scenes=[3, 2, 3, 0],
                        mappings=[[20, 0, 8, "stable"]], require_execution=[p.name for p in paths],
                        events=[{"frame": 800, "expect": {"fx_live.enabled": 3}},
                                {"frame": 1600, "cc": 20, "value": 127},
                                {"frame": 2750, "expect": {"slot0.param_byte1": 100}},
                                {"frame": 3200, "scene": 1},
                                {"frame": 5200, "expect": {"llp_edit.scene": 1, "fx_live.enabled": 2}},
                                {"frame": 6400, "scene": 0},
                                {"frame": 10500, "expect": {"llp_edit.scene": 0, "fx_live.enabled": 3}}])
    script = out / (name + ".json")
    script.write_text(json.dumps(scenario))
    dest = out / name
    cmd = [ROOT / "tools/compumulator.sh", "run", "--mode", "strict", "--firmware", firmware,
           "--scenario", script, "--out", dest]
    for path in paths:
        cmd.extend(["--module", path])
    result = subprocess.run(cmd, capture_output=True, text=True)
    if not (dest / "report.json").is_file():
        raise RuntimeError(f"{name}: {result.stderr[-1000:]}")
    r = json.loads((dest / "report.json").read_text())
    faults = sum(r["after"][key]-v for key,v in r["before"].items() if key.endswith(".faults"))
    passed = (result.returncode == 0 and not faults and not r["late_blocks"] and
              not r["masked_blocks"] and not r["overwritten_blocks"] and
              (dma == "minimal" or r["last_dma_frames"] == dma))
    return dict(case=name, passed=passed, dma=r["last_dma_frames"], irq_percent=r["cpu0_irq_percent"],
                peak_us=r["irq_peak_us"], slack_us=r["minimum_slack_us"], dma_faults=faults,
                latency=r["impulse_latency_frames"], diagnostics=[d["reason"] for d in r["diagnostics"]])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("firmware", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--jobs", type=int, default=2)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        rows = list(pool.map(lambda item: run(item, args.firmware.resolve(), args.output.resolve()), cases()))
    # Compare the live parameter fingerprint at both edits to independent
    # captures that recalled the named mode from a saved LLFX snapshot.
    def report(name):
        return json.loads((args.output / name / "report.json").read_text())
    switch = report("mode-edit")
    states = [e["state"]["slot0.budget_key"] for e in switch["events"] if "check" in e["event"]]
    assert states == [report(name)["after"]["slot0.budget_key"] for name in
                      ("band-20-add-dma8", "resynth-256-dma8")]
    reference = report("bypass-reference")["impulse_latency_frames"]
    assert all(row["latency"] == reference for row in rows if row["dma"] == 8)
    (args.output / "summary.json").write_text(json.dumps(rows, indent=2)+"\n")
    for row in rows:
        print(row["case"], row["passed"], round(row["irq_percent"], 1), round(row["peak_us"], 2), row["diagnostics"])
    raise SystemExit(any(not row["passed"] for row in rows))
