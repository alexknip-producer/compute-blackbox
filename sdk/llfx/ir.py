# SPDX-License-Identifier: GPL-3.0-only
"""Import a WAV into one named, independently installable LIR1 library slot."""
import argparse
import array
import cmath
import math
from pathlib import Path
import struct
import subprocess
import sys
import zlib

DIRECT, SHORT, BLOCK, LIMIT = 32, 512, 128, 8192


def samples(path):
    rate, channels = (int(x) for x in subprocess.check_output([
        "ffprobe", "-v", "error", "-select_streams", "a:0", "-show_entries",
        "stream=sample_rate,channels", "-of", "csv=p=0", path], text=True).strip().split(","))
    if channels not in (1, 2):
        raise ValueError(f"{path}: expected mono or stereo audio")
    filters = ["pan=mono|c0=0.5*c0+0.5*c1"] if channels == 2 else []
    if rate != 48000:
        filters += ["aresample=48000:resampler=soxr:precision=28", f"volume={rate/48000}"]
    # Read one extra output tap so an oversized source fails instead of
    # becoming a silently truncated "full" response.
    filters.append(f"atrim=end_sample={LIMIT + 1}")
    raw = subprocess.check_output(["ffmpeg", "-v", "error", "-i", path, "-map", "0:a:0",
                                   "-af", ",".join(filters),
                                   "-f", "f32le", "-"])
    values = array.array("f")
    values.frombytes(raw)
    if sys.byteorder != "little":
        values.byteswap()
    if not 0 < len(values) <= LIMIT or not all(math.isfinite(x) and abs(x) <= 16 for x in values):
        raise ValueError(f"{path}: accept 1..{LIMIT} finite taps at 48 kHz, magnitude <= 16")
    return list(values)


def cabinet_taps(taps):
    """Calibrate one cabinet for both the 512-tap head and the full response."""
    # For any input bounded by A, FIR output is bounded by A * sum(abs(h)).
    # Every prefix obeys the same bound. Reserve 1% on hot IRs for the
    # quantized spectra and float arithmetic used by the real processor.
    peak_gain = math.fsum(map(abs, taps))
    if peak_gain <= 1.0:
        return taps
    gain = 0.99 / peak_gain
    return [tap * gain for tap in taps]


def fft(x):
    if len(x) == 1:
        return x
    a, b = fft(x[::2]), fft(x[1::2])
    t = [v * cmath.exp(-2j*math.pi*k/len(x)) for k, v in enumerate(b)]
    return [u+v for u,v in zip(a,t)] + [u-v for u,v in zip(a,t)]


def partition(chunk, block):
    bins = fft(chunk + [0.]*(2*block-len(chunk)))[:block+1]
    # Pack real Nyquist in the imaginary DC word. Each real IR has B complex pairs.
    pairs = [bins[0].real, bins[-1].real]
    for v in bins[1:-1]:
        pairs.extend((v.real, v.imag))
    scale = max(map(abs, pairs))/32767 or 1.
    return struct.pack("<f" + "h"*len(pairs), scale, *(round(v/scale) for v in pairs))


def encode(taps, slot, name):
    raw_name = name.encode("ascii")
    if not 0 <= slot < 32 or not 1 <= len(raw_name) <= 19 or any(c < 32 or c > 126 for c in raw_name):
        raise ValueError("slot must be 0..31 and name 1..19 printable ASCII characters")
    if not 1 <= len(taps) <= LIMIT or any(not math.isfinite(x) or abs(x) > 16 for x in taps):
        raise ValueError(f"expected 1..{LIMIT} finite 48 kHz taps of magnitude <= 16")
    data = bytearray(struct.pack("<32f", *(list(taps[:DIRECT])+[0.]*DIRECT)[:DIRECT]))
    for offset in range(DIRECT, min(len(taps), SHORT), DIRECT):
        data += partition(taps[offset:offset+DIRECT], DIRECT)
    for offset in range(SHORT, len(taps), BLOCK):
        data += partition(taps[offset:offset+BLOCK], BLOCK)
    image = struct.pack("<4sHHIII20s", b"LIR1", 1, slot, 44+len(data), 48000, len(taps), raw_name) + data
    return image + struct.pack("<I", zlib.crc32(image))


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("wav", type=Path)
    cli.add_argument("output", type=Path)
    cli.add_argument("--slot", type=int, choices=range(8), required=True, help="CAB IR library slot (0–7)")
    cli.add_argument("--name")
    args = cli.parse_args()
    image = encode(cabinet_taps(samples(args.wav)), args.slot, args.name or args.wav.stem)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(image)
