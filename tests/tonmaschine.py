"""TONMASCHINE host smoke and streaming regressions."""
import ctypes as C
import json
import math
import os
from pathlib import Path
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[1]
SRC=ROOT/"modules/pedal-effects/tonmaschine.c"
SPEC=json.loads(SRC.with_suffix(".json").read_text())
D=[0,30,0,0,65,0,49]+[0]*9
S=C.c_uint8*SPEC["state_bytes"]
P=C.c_uint8*16
FS=1<<23

def render(fn,s,p,x,n):
    out=[]
    for i in range(0,len(x),n*2):
        a=(C.c_int32*len(x[i:i+n*2]))(*x[i:i+n*2])
        fn(s,P(*p),a,len(a)//2)
        out.extend(a)
    return out

def amp(a):
    return math.sqrt(sum(x*x for x in a)/len(a))

if __name__=="__main__":
    with tempfile.TemporaryDirectory() as tmp:
        lib=Path(tmp)/"host.so"
        subprocess.run([os.environ.get("CC","cc"),"-std=c11","-O2","-Wall","-Wextra","-Werror",
                        "-ffp-contract=off","-shared","-fPIC","-DLLFX_HEADROOM=1",
                        "-I"+str(ROOT/"sdk/llfx"),str(SRC),"-o",str(lib)],check=True)
        handle=C.CDLL(str(lib))
        fn=handle.llfx_process
        fn.argtypes=[C.c_void_p,C.POINTER(C.c_uint8),C.POINTER(C.c_int32),C.c_uint]
        fn.restype=None
        assert render(fn,S(),D,[0]*1024,8)==[0]*1024
        x=[v for i in range(9600) for v in [int(.08*FS*(math.sin(2*math.pi*110*i/48000)+math.sin(2*math.pi*164.814*i/48000)))]*2]
        for mode in range(4):
            p=D.copy(); p[0]=mode; p[2]=65; p[3]=45
            s,t=S(),S()
            a=render(fn,s,p,x,8); b=render(fn,t,p,x,16)
            assert a==b and bytes(s)==bytes(t)
            assert amp(a[9600:])>1000
            assert all(a[i]==a[i+1] for i in range(0,len(a),2))
            assert all(-8*FS<=v<8*FS for v in a)
            tail=render(fn,s,p,[0]*96000,16)
            assert amp(tail[-960:])<50
        p=D.copy(); p[5]=61; p[6]=0
        assert render(fn,S(),p,x,8)==x
        print("TONMASCHINE: silence, four wave modes, chord output, exact DMA8/16, dry unity, decay OK")
