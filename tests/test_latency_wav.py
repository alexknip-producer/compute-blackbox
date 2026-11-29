"""Simultaneous reference, different onset and peak, and a known input skew."""
import csv
import io
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from scipy.io import wavfile


def main():
    rate = 44100
    with tempfile.TemporaryDirectory() as folder:
        direct = np.zeros((3 * rate, 2), dtype=np.int16)
        pedal = direct.copy()
        for sample in range(8000, 120000, 11057):
            direct[sample, 0] = pedal[sample, 0] = 12000
            direct[sample + 2, 1] = 12000
            pedal[sample + 135, 1] = -1000
            pedal[sample + 145, 1] = 15000
        reference = Path(folder, "reference.wav")
        capture = Path(folder, "pedal.wav")
        wavfile.write(reference, rate, direct)
        wavfile.write(capture, rate, pedal)
        tool = Path(__file__).resolve().parents[1] / "tools" / "latency_wav.py"
        for threshold in (-50, -40, -30):
            proc = subprocess.run([sys.executable, str(tool), str(capture), "--calibration",
                                   str(reference), "--threshold-db", str(threshold)],
                                  check=True, capture_output=True, text=True)
            rows = list(csv.DictReader(io.StringIO(proc.stdout)))
            assert len(rows) == 11
            assert all(float(r["onset_frames_corrected"]) == 133 for r in rows)
            assert all(float(r["peak_frames_corrected"]) == 143 for r in rows)
    print("Calibrated WAV: 11 impulses, onset 133 and peak 143 frames at three thresholds")


if __name__ == "__main__":
    main()
