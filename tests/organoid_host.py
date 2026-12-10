"""ORGANOID host DSP checks; no device/toolchain required."""
import ctypes as C
import math
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FS = 48000
STATE = 8428

def settings(stops=(50, 70, 40, 30), dry=0, agc=0, threshold=25, attack=60, release=450):
    return (*stops, dry, agc, threshold, attack & 255, attack >> 8,
            release & 255, release >> 8, 0, 0, 0, 0, 0)

with tempfile.TemporaryDirectory() as work:
    lib = Path(work) / "organoid.so"
    subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-shared", "-fPIC", "-DLLFX_SAMPLE_RATE=48000", "-DLLFX_HEADROOM=1",
                    "-I" + str(ROOT / "sdk/llfx"),
                    str(ROOT / "modules/pedal-effects/organoid.c"), "-o", str(lib)], check=True)
    dll = C.CDLL(str(lib))
    proc = dll.llfx_process
    proc.argtypes = [C.c_void_p, C.POINTER(C.c_uint8), C.POINTER(C.c_int32), C.c_uint]
    proc.restype = None

    def render(parts, block):
        state = (C.c_uint32 * (STATE // 4))()
        result = []
        for source, params in parts:
            p = (C.c_uint8 * 16)(*params)
            for i in range(0, len(source), 2 * block):
                buf = (C.c_int32 * len(source[i:i+2*block]))(*source[i:i+2*block])
                proc(state, p, buf, len(buf)//2)
                result.extend(buf)
        return result

    # Two notes; block boundaries must never alter pitch alignment or control ramps.
    chord = [int(200000*math.sin(2*math.pi*110*i/FS)+
                 150000*math.sin(2*math.pi*165*i/FS)) for i in range(16384)]
    stereo = [v for x in chord for v in (x, x//2)]
    parts = [(stereo, settings()), (stereo, settings(agc=1)),
             (stereo, settings(agc=0, attack=10, release=200)),
             (stereo, settings(stops=(0,100,0,0), dry=50))]
    ref = render(parts, 8)
    for block in (16,32,64):
        assert ref == render(parts, block), f"block mismatch: {block}"
    assert any(ref)
    assert render([(stereo, settings(stops=(0,0,0,0), dry=100))], 16) == stereo
    wet = render([(stereo, settings())], 16)
    assert wet[::2] == wet[1::2]
    # With AGC off the wet path remains linear at steady state.
    plateau = [300000,300000]*32768
    p = settings(stops=(0,100,0,0), attack=1)
    lo = render([(plateau, p)], 16)[-1]
    hi = render([([v*4 for v in plateau], p)], 16)[-1]
    assert lo > 0 and abs(hi-4*lo) <= 4
    loud = render([(plateau, settings(stops=(0,100,0,0), agc=1, attack=1))], 16)[-1]
    assert loud > lo * 2
    assert not any(render([([0,0]*2048, settings(agc=1))],16))
    print("ORGANOID: block invariance 8/16/32/64, stereo dry, mono wet, linear AGC OFF, AGC ON, silence and live edits passed")
