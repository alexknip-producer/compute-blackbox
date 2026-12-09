"""Verify STEREOTOOL against the matrix specification at DMA8 and DMA16."""
import ctypes as ct
import json
import math
import os
from pathlib import Path
import random
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "modules/pedal-effects/stereotool/stereotool.c"
SPEC = json.loads(SOURCE.with_name("module.json").read_text())
D = (24, 100, 50, 0, 0, 0)
FS = 8 << 23
P = ct.c_uint8 * 16


def call(process, state, p, x):
    pcm = (ct.c_int32 * len(x))(*x)
    process(state, P(*p), pcm, len(x)//2)
    return list(pcm)


def reference(p, l, r):
    g, w, pan, ms, il, ir = p
    gain = 10**((g-24)/20)
    m, s = (l+r)*gain/2, (l-r)*gain*w/200
    l, r = m+s, m-s
    l *= math.cos(max(0, pan-50)*math.pi/100)
    r *= math.cos(max(0, 50-pan)*math.pi/100)
    if ms:
        l, r = (l+r)/math.sqrt(2), (l-r)/math.sqrt(2)
    if il:
        l = -l
    if ir:
        r = -r
    return [max(-FS, min(FS-1, int(x))) for x in (l, r)]


def verify(process, State):
    rng = random.Random(72)
    x = [-FS, FS-1, 12345679, -12345679] * 8
    assert call(process, State(), D, x) == x
    assert call(process, State(), (24,0,50,0,0,1), [1000,3000]*8) == [2000,-2000]*8
    assert call(process, State(), (24,200,50,0,0,0), [1000,-1000]*8) == [2000,-2000]*8
    for pan, expected in ((0,[1000,0]),(100,[0,3000])):
        assert call(process, State(), (24,100,pan,0,0,0), [1000,3000]*8) == expected*8
    p = (24,100,50,1,0,0)
    x = [123456, -246813]*8
    encoded = call(process, State(), p, x)
    restored = call(process, State(), p, encoded)
    assert max(abs(a-b) for a,b in zip(x,restored)) <= 3
    assert call(process, State(), (48,100,50,0,0,0), [FS-1,-FS]*8) == [FS-1,-FS]*8

    def params():
        return (rng.randrange(49),rng.randrange(201),rng.randrange(101),
                rng.randrange(2),rng.randrange(2),rng.randrange(2))

    # Exercise every gain and pan setting as well as randomized combinations.
    cases = [(g,100,50,0,0,0) for g in range(49)]
    cases += [(24,100,pan,0,0,0) for pan in range(101)]
    cases += [params() for _ in range(3000)]
    for p in cases:
        x = [rng.randrange(-1000000,1000000) for _ in range(16)]
        y = call(process, State(), p, x)
        expected = sum([reference(p,*x[i:i+2]) for i in range(0,len(x),2)], [])
        assert all(abs(a-b)<=max(12,abs(b)*.00002) for a,b in zip(y,expected)), (p,y,expected)

    s,t = State(),State()
    for k in range(1000):
        if k%4==0:
            p = params()
        x = [rng.randrange(-FS,FS) for _ in range(32)]
        assert call(process,s,p,x) == call(process,t,p,x[:16])+call(process,t,p,x[16:])
        assert bytes(s)==bytes(t)
    # A polarity change ramps continuously for 64 samples, then settles.
    state = State()
    call(process,state,D,[64000,64000]*8)
    p = (24,100,50,0,0,1)
    right = []
    for _ in range(8):
        right.extend(call(process,state,p,[64000,64000]*8)[1::2])
    assert right == [64000-2000*(n+1) for n in range(64)]
    assert call(process,state,p,[64000,64000]*8) == [64000,-64000]*8
    for _ in range(8):
        call(process,state,D,[64000,64000]*8)
    x = [-FS,FS-1]*8
    assert call(process,state,D,x)==x
    print("STEREOTOOL: identity, matrix, clipping, M/S, ramp, DMA8/16 OK", flush=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        library = work / "host.so"
        subprocess.run([os.environ.get("CC","cc"), "-std=c11","-O2","-Wall","-Wextra","-Werror",
                        "-ffp-contract=off","-shared","-fPIC","-DLLFX_HEADROOM=1",
                        "-I"+str(ROOT/"sdk/llfx"),str(SOURCE),"-o",str(library)],check=True)
        host = ct.CDLL(str(library)).llfx_process
        verify(host,ct.c_uint8*SPEC["state_bytes"])
        if len(sys.argv)>1:
            from latency_modules import module
            process, State = module(sys.argv[1],work/"native",count_instructions=True)
            verify(process,State)
            state = State()
            peak = 0
            for p in (D,(48,200,25,1,1,0),(0,0,75,0,0,1),D):
                process.instructions.value = 0
                call(process,state,p,[10000,-20000]*8)
                peak = max(peak,process.instructions.value)
            print("Model peak instructions per tested 8-frame call:",peak)
