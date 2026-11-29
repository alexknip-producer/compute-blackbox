"""Emit a 32-phase 12-tap windowed-sinc filter for USB-only 44.1/48 kHz ASRC."""
from math import cos, pi, sin

print("static const short usb_coeff[32][12] = {")
for phase in range(32):
    taps = []
    for i in range(12):
        x = i - 5 - phase / 32
        sinc = sin(.87 * pi * x) / (pi * x) if x else .87
        taps.append(sinc * (.5 + .5 * cos(pi * x / 6)))
    q = [round(t / sum(taps) * 16384) for t in taps]
    q[5] += 16384 - sum(q)
    assert sum(abs(x) for x in q) < 32768
    print("    {" + ", ".join(map(str, q)) + "},")
print("};")
