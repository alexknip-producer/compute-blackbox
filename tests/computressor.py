"""Exercise the shipped stereo AGC, including the two ends of long swells."""
import math
import random
import sys
import tempfile
from pathlib import Path

from latency_modules import Params, call, module


def settings(attack=10, release=450, volume=0, dry=0):
    return Params(25, attack & 255, attack >> 8, release & 255, release >> 8,
                  volume + 60, dry)


with tempfile.TemporaryDirectory() as work:
    process, State = module(sys.argv[1] if len(sys.argv) > 1 else "web/modules/pedal-effects-v1/computressor.llfx", Path(work)/"model")

    def render(source, params, block=8):
        state = State()
        result = []
        for i in range(0, len(source), 2*block):
            result.extend(call(process, state, params, source[i:i+2*block]))
        return result

    # Anti-phase stereo must still open the key. An inaudible side must stay silent.
    rng = random.Random(4242)
    noise = [rng.randrange(-830, 831) for _ in range(48000)]
    note = [int(500000*math.cos(2*math.pi*110*i/48000)) for i in range(48000)]
    decay = [int(x*math.exp(-i/6500)) for i,x in enumerate(note)]
    source = [v for x in noise+note+decay+noise for v in (x,-x)]
    wet = render(source, settings())
    for block in (16, 32):
        assert wet == render(source, settings(), block)
    assert not any(wet[:96000])
    assert wet[1::2] == [-x for x in wet[::2]]
    assert max(map(abs, wet[2*90000:2*96000])) > 2*max(note)
    assert all(abs(y) <= abs(x) for x,y in zip(source[-48000:], wet[-48000:]))
    assert render(source, settings(volume=-60, dry=100)) == source
    half = render(source, settings(dry=50))
    assert max(abs(2*h-w-d) for h,w,d in zip(half,wet,source)) <= 2

    # Constant-amplitude excitation makes the envelope directly measurable.
    plateau = [500000,0]*48000
    double = plateau+[0,0]*48000+plateau
    slow = render(double, settings(attack=1000,release=20))
    assert not any(slow[1::2])
    for start in (0, 96000):
        onset = slow[2*start:2*(start+48000):2]
        assert onset[48] < onset[480] < onset[4800] < onset[24000] < onset[-1]
        assert .60 < onset[-1] / (8388608*.25 / (1+.004*8388608/500000)) < .65
        assert max(abs(b-a) for a,b in zip(onset,onset[1:])) < 200
    # A live edit must refresh each coefficient independently. The 64-sample
    # mix ramp must also finish at the same sample regardless of DMA.
    edits = [settings(), settings(attack=1), settings(attack=1, release=20),
             settings(attack=1, release=20, volume=6),
             settings(attack=1, release=20, volume=6, dry=100)]
    edits[3][0] = edits[4][0] = 45

    def edited(block):
        state = State()
        outputs = []
        for n, params in enumerate(edits):
            part = source[96000+n*2048:96000+(n+1)*2048]
            outputs.extend(v for start in range(0, len(part), 2*block)
                           for v in call(process, state, params, part[start:start+2*block]))
        return outputs

    changed = edited(8)
    assert changed == edited(16) == edited(32)
    assert changed[-1920:] == source[96000+4*2048+128:96000+5*2048]
    print("Stereo link, DMA8/16/32, live edits, dry crossfade, sustain, decay, noise and repeated 1 s swells passed")
