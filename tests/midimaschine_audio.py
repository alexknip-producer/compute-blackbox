"""Measure recognition on the 24 labelled plucks in Cycfi Q test/audio_files."""
from array import array
import argparse
import re
from pathlib import Path
from statistics import median
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
OPEN_KEYS = {-2: 30, -1: 35, 1: 40, 2: 45, 3: 50, 4: 55, 5: 59, 6: 64}


def compare(audio, work):
    for divisor in (4, 3):
        runner = work / "tracker"
        subprocess.run(["cc", "-std=c11", "-O2", f"-DTRACK_DIV={divisor}", "-Isdk/llfx",
                        "tests/midimaschine.c", "-lm", "-o", runner], cwd=ROOT, check=True)
        delays, wrong, extra, correct = [], 0, 0, 0
        for path in sorted(audio.glob("*.wav")):
            name = re.match(r"(-?\d)([abc])-", path.name)
            if not name:
                continue
            key = OPEN_KEYS[int(name[1])] + 12 * "abc".index(name[2])
            raw = subprocess.check_output(["ffmpeg", "-v", "error", "-i", path, "-ac", "1",
                                           "-ar", "48000", "-f", "s16le", "-"])
            signal = array("h", raw)
            start = next(i for i, sample in enumerate(signal) if abs(sample) > 655)
            # Retain the noise lead-in before each pluck. The short assessment
            # interval avoids scoring subsequent performances in the same WAV.
            end = start + 24000
            output = subprocess.check_output([runner, "--pcm", str(int(key < 40))], input=raw[:2*end])
            notes = [tuple(map(int, row.split())) for row in output.splitlines()]
            window = [(t, k) for t, k in notes if start-480 <= t < end]
            first = next((t for t, k in window if k == key), None)
            latency = (first-start)/48 if first is not None else None
            if latency is not None:
                delays.append(latency)
            correct += bool(window and window[0][1] == key)
            wrong += sum(k != key for _, k in window)
            extra += max(0, sum(k == key for _, k in window)-1)
            print(48000//divisor, path.stem, key, latency, window)
        print(f"{48000//divisor} Hz: {correct}/24 first keys, {wrong} wrong Note Ons, "
              f"{extra} extra correct-key Note Ons, {len(delays)} recognized, "
              f"median {median(delays):.2f} ms, range {min(delays):.2f}–{max(delays):.2f} ms")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("audio", type=Path)
    with tempfile.TemporaryDirectory() as work:
        compare(parser.parse_args().audio, Path(work))
