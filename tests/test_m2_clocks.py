"""Synthetic export with stable ratios, skew from nominal and an incomplete end frame."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from m2_clocks import analyze

for nominal in (44100, 48000):
    rate = nominal * 1.0004
    rows = ({"Time [s]": i/(512*rate), "MCLK": i % 2, "BCLK": (i//4) % 2,
             "LRCK": (i//256) % 2} for i in range(3100))
    hz, bounds, ppm = analyze(rows, nominal)
    assert abs(ppm - 400) < 1e-6
    assert abs(hz["MCLK"] - rate * 256) < 1e-5
    assert bounds == {"BCLK": (64, 64), "MCLK": (256, 256)}
print("PASS: synthetic 44.1/48 clock exports, ratios and ppm")
