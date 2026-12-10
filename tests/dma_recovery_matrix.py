"""Profile the reported played presets using actual installed binaries and a shared DI."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import subprocess

from dma_admission_compumulator import MODULES, ROOT

POLY = {
    "DRIVE": 90,
    "SUB": 69,
    "OCT UP": 78,
    "Q": 40,
    "FLATTEN": 97,
    "ATTACK": 0,
    "RELEASE": 600,
    "DRIFT": 100,
    "DRIFT RATE": 56,
    "DRIFT PHASE": 0,
    "DRY": 0,
    "WET": 49,
}
NEBEL = {"SPREAD": 2, "WIDTH": 0, "FEEDBACK": 28}
ORGAN = {"16'": 50, "THRESHOLD": 25}
PARAMS = {"poly24": POLY, "organoid": ORGAN, "nebelmaschine": NEBEL}
CHAINS = [[]] + [[fx] for fx in PARAMS] + [["poly24", "nebelmaschine"], list(PARAMS)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("firmware", "di", "out"):
        parser.add_argument(key, type=Path)
    parser.add_argument("--library", type=Path, default=MODULES)
    parser.add_argument(
        "--characterize", action="store_true", help="record baseline failures"
    )
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)

    def run(case):
        chain, dma = case
        name = ("-".join(chain) or "thru") + "-" + str(dma)
        spec = dict(
            modules=[str(args.library.resolve() / (fx + ".llfx")) for fx in chain],
            dma=dma,
            dsp_limit=80,
            parameters={str(i): PARAMS[fx] for i, fx in enumerate(chain)},
            events=[
                dict(
                    frame=128,
                    expect={"fx_live.enabled": (1 << len(chain)) - 1, "llp_missing": 0},
                )
            ],
            require_execution=[fx + ".llfx" for fx in chain],
        )
        path = args.out / (name + ".json")
        path.write_text(json.dumps(spec))
        dest = args.out / name
        with path.with_suffix(".log").open("w") as log:
            result = subprocess.run(
                [
                    ROOT / "tools/compumulator.sh",
                    "run",
                    "--mode",
                    "strict",
                    "--input",
                    args.di,
                    "--firmware",
                    args.firmware,
                    "--scenario",
                    path,
                    "--out",
                    dest,
                ],
                stdout=log,
                stderr=subprocess.STDOUT,
            )
        report = json.loads((dest / "report.json").read_bytes())
        return dict(
            case=name,
            status=result.returncode,
            dma=report["last_dma_frames"],
            mask=report["after"]["fx_live.enabled"],
            cpu=report["cpu0_irq_percent"],
            peak=report["irq_peak_us"],
            late=report["late_blocks"],
            reason=report["failure"],
            diagnostics=[d["reason"] for d in report["diagnostics"]],
        )

    cases = [
        (chain, dma) for chain in CHAINS for dma in (8, 16, 32, 64, 128, "minimal")
    ]
    with ThreadPoolExecutor(4) as pool:
        rows = list(pool.map(run, cases))
    (args.out / "summary.json").write_text(json.dumps(rows, indent=2) + "\n")
    if not args.characterize:
        assert all(r["status"] == 0 and not r["late"] for r in rows), [
            r for r in rows if r["status"] or r["late"]
        ]


if __name__ == "__main__":
    main()
