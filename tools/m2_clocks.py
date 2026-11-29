"""Measure clocks in a logic analyzer's digital transition CSV (seconds, logic 0/1)."""
import argparse
import csv
import math
import sys


def analyze(rows, nominal):
    names = ("LRCK", "BCLK", "MCLK")
    count = dict.fromkeys(names, 0)
    first, last = {}, {}
    previous, previous_time = None, -math.inf
    edges_at_frame = {}
    bounds = {}
    for row in rows:
        t = float(row["Time [s]"])
        levels = {name: int(row[name]) for name in names}
        if not math.isfinite(t) or t < previous_time or any(v not in (0, 1) for v in levels.values()):
            raise ValueError("expected ordered transition times in seconds and binary levels")
        previous_time = t
        if previous:
            for name in names:
                if not previous[name] and levels[name]:
                    count[name] += 1
                    first.setdefault(name, t)
                    last[name] = t
            if not previous["LRCK"] and levels["LRCK"]:
                for name in ("BCLK", "MCLK"):
                    if name in edges_at_frame:
                        edges = count[name] - edges_at_frame[name]
                        lo, hi = bounds.get(name, (edges, edges))
                        bounds[name] = min(lo, edges), max(hi, edges)
                    edges_at_frame[name] = count[name]
        previous = levels
    if any(count[n] < 2 or last[n] <= first[n] for n in names):
        raise ValueError("capture must contain multiple rising edges of each clock")
    hz = {n: (count[n] - 1) / (last[n] - first[n]) for n in names}
    return hz, bounds, (hz["LRCK"] / nominal - 1) * 1e6


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture")
    parser.add_argument("--rate", type=int, choices=(44100, 48000), required=True)
    args = parser.parse_args()
    with open(args.capture, newline="", encoding="utf-8-sig") as stream:
        hz, bounds, ppm = analyze(csv.DictReader(stream), args.rate)
    output = csv.writer(sys.stdout)
    output.writerow(("clock", "measured_hz", "cycles_per_LRCK", "edges_min", "edges_max", "LRCK_ppm"))
    for clock, freq in hz.items():
        output.writerow((clock, f"{freq:.3f}", f"{freq/hz['LRCK']:.5f}",
                         *bounds.get(clock, (1, 1)), f"{ppm:.2f}" if clock == "LRCK" else ""))
