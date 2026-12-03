"""Repeatable 48 kHz DI using recorded electric guitar plucks from Cycfi Q."""
from array import array
from io import BytesIO
from pathlib import Path
import sys
from urllib.request import urlopen
import wave

BASE = ("https://raw.githubusercontent.com/cycfi/q/"
        "b813c798bd0c12e02c7b8f0abe4944fb17cb8458/test/audio_files/")
RATE = 48000


def pluck(name):
    with urlopen(BASE + name + ".wav", timeout=30) as reply:
        wav = reply.read()
    with wave.open(BytesIO(wav), "rb") as stream:
        assert (stream.getnchannels(), stream.getsampwidth(), stream.getframerate()) == (1, 2, 44100)
        pcm = array("h", stream.readframes(stream.getnframes()))
    onset = next(i for i, sample in enumerate(pcm) if abs(sample) > 400)
    start = max(0, onset - 64)
    for i in range(28800):
        index, fraction = divmod(i * 147, 160)
        x, y = pcm[start + index:start + index + 2]
        yield (x * (160 - fraction) + y * fraction) // 160


def main(directory):
    directory.mkdir(parents=True, exist_ok=True)
    samples = [0] * (RATE * 3)
    note = list(pluck("1a-Low-E"))
    for offset, name in [(12000, "1a-Low-E"), (72480, "4a-G"), (72840, "5a-B"),
                         (73200, "6a-High-E")]:
        for i, sample in enumerate(note if name == "1a-Low-E" else pluck(name)):
            # Short fade prevents the excerpt boundary from becoming a new DI transient.
            envelope = min(256, i, 28799 - i)
            samples[offset + i] += sample * envelope // (256 * 4)
    samples[72000:72000 + len(note)] = [
        dry + signal * min(256, i, 28799 - i) // (256 * 4)
        for i, (dry, signal) in enumerate(zip(samples[72000:], note))
    ]
    stereo = array("h", (v for sample in samples for v in (sample, sample)))
    with wave.open(str(directory / "di.wav"), "wb") as stream:
        stream.setparams((2, 2, RATE, 0, "NONE", ""))
        stream.writeframes(stereo.tobytes())
    (directory / "di.pcm").write_bytes(array("i", (v * 256 for v in stereo)).tobytes())


if __name__ == "__main__":
    main(Path(sys.argv[1]))
