"""Measure isolated impulses in a simultaneous stereo RME recording (L reference, R return)."""
import argparse
import csv
import sys

import numpy as np
from scipy.io import wavfile


def impulses(path, threshold_db):
    rate, data = wavfile.read(path)
    if data.ndim != 2 or data.shape[1] != 2 or len(data) < rate // 4:
        raise ValueError(f"{path}: expected a stereo recording with 100 ms of leading silence")
    x = data.astype(np.float64)
    if not np.isfinite(x).all():
        raise ValueError(f"{path}: non-finite samples")
    quiet = x[:rate // 10]
    dc = np.median(quiet, axis=0)
    x = np.abs(x - dc)
    noise = 1.4826 * np.median(np.abs(quiet - dc), axis=0)
    # Fixed absolute noise floor per channel. Relative threshold thereafter
    # uses each response's own peak, so different AMP gains can be compared.
    trigger = max(10 * noise[0], 0.1 * x[:, 0].max())
    edges = np.flatnonzero(x[:, 0] > trigger)
    step = rate // 5
    hits = edges[np.r_[True, np.diff(edges) > step]] if edges.size else []
    result = []
    for hit in hits:
        start, end = hit - rate // 100, hit + rate // 20
        if start < rate // 10 or end > len(x):
            raise ValueError(f"{path}: pulse too close to beginning or end")
        window = x[start:end]
        peak = window.max(axis=0)
        cut = np.maximum(8 * noise, peak * 10 ** (threshold_db / 20))
        if np.any(peak <= cut) or np.any(peak == 0):
            raise ValueError(f"{path}: unresolved response near frame {hit}")
        t = (window > cut).argmax(axis=0)
        p = window.argmax(axis=0)
        result.append((int(hit), int(t[1] - t[0]), int(p[1] - p[0])))
    if not result:
        raise ValueError(f"{path}: no reference impulses found")
    return rate, result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture")
    parser.add_argument("--calibration", required=True, help="direct split into both inputs, same cables and settings")
    parser.add_argument("--threshold-db", type=float, default=-40)
    args = parser.parse_args()
    if not -100 < args.threshold_db < 0:
        parser.error("threshold must be between -100 and 0 dB")
    rate, cal = impulses(args.calibration, args.threshold_db)
    sr, raw = impulses(args.capture, args.threshold_db)
    if sr != rate:
        parser.error("sample rates differ")
    offsets = np.median(np.asarray(cal)[:, 1:], axis=0)
    diff = np.asarray(raw)[:, 1:] - offsets
    writer = csv.writer(sys.stdout)
    writer.writerow(("reference_frame", "onset_frames_corrected", "peak_frames_corrected"))
    for row, corrected in zip(raw, diff):
        writer.writerow((row[0], *corrected))
    for col, label in enumerate(("onset", "peak")):
        values = 1000 * diff[:, col] / rate
        print(f"{label}: n={len(values)}, calibration={offsets[col]:g} frames, "
              f"median={np.median(values):.3f} ms, p95={np.percentile(values, 95):.3f} ms, "
              f"range={values.min():.3f}..{values.max():.3f} ms", file=sys.stderr)


if __name__ == "__main__":
    main()
