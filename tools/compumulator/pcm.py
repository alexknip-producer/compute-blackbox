"""Interleaved, right-aligned PCM24 throughout the harness."""

from array import array
import math
import sys
import wave


def words(data):
    values = array("i")
    values.frombytes(data)
    if sys.byteorder != "little":
        values.byteswap()
    return values


def little(values):
    values = array("i", values)
    if sys.byteorder != "little":
        values.byteswap()
    return values.tobytes()


def read(path):
    with wave.open(str(path), "rb") as w:
        width, channels = w.getsampwidth(), w.getnchannels()
        if (
            w.getframerate() != 48000
            or width not in (2, 3, 4)
            or channels not in (1, 2)
            or w.getcomptype() != "NONE"
        ):
            raise ValueError("expected mono/stereo 48 kHz integer PCM16, 24 or 32")
        data = w.readframes(w.getnframes())
        if not data or len(data) != w.getnframes() * channels * width:
            raise ValueError("empty or truncated WAV")
    values = array("i")
    for i in range(0, len(data), width):
        v = int.from_bytes(data[i : i + width], "little", signed=True)
        v = v << 8 if width == 2 else v >> 8 if width == 4 else v
        values.append(v)
        if channels == 1:
            values.append(v)
    return values


def wav(path, values, rate=48000):
    with wave.open(str(path), "wb") as w:
        w.setparams((2, 3, rate, 0, "NONE", ""))
        w.setnframes(len(values) // 2)
        for i in range(0, len(values), 32768):
            w.writeframesraw(
                b"".join(int(s).to_bytes(3, "little", signed=True) for s in values[i : i + 32768])
            )


def probe(frames=12000):
    # Isolated leading impulse for latency followed by two decaying plucked notes.
    v = array("i")
    for i in range(frames):
        t = (i - 480) / 48000
        s = 1600000 if i == 64 else 0
        if t >= 0:
            s = round(
                800000
                * math.exp(-7 * t)
                * (math.sin(2 * math.pi * 110 * t) + 0.4 * math.sin(2 * math.pi * 330 * t))
            )
        v.extend((s, s))
    return v


def inspect(output, windows):
    faults = []
    for w in windows:
        a, b = w["start"], w["end"]
        if not 0 <= a < b <= len(output) // 2:
            faults.append((a, "PCM assertion outside recorded audio"))
            continue
        if type(w.get("window", 1)) is not int or w.get("window", 1) <= 0:
            raise ValueError("PCM window length must be a positive frame count")
        for start in range(a, b, w.get("window", b - a)):
            stop = min(b, start + w.get("window", b - a))
            data = output[2 * start : 2 * stop]
            peak = max(abs(x) for x in data)
            rms = math.sqrt(sum(x * x for x in data) / len(data))
            if rms < w.get("min_rms", 0):
                faults.append((start, f"signal RMS {rms:.1f} below {w['min_rms']}"))
            if peak > w.get("max_peak", 8388608):
                faults.append((start, f"peak {peak} above {w['max_peak']}"))
            if "max_step" in w:
                first = max(1, start)
                for i in range(first, stop):
                    if (
                        max(abs(output[2 * i + c] - output[2 * i + c - 2]) for c in (0, 1))
                        > w["max_step"]
                    ):
                        faults.append((i, "unexpected PCM discontinuity"))
                        break
    return faults
