"""TNMSCHN EP: real output, tail, off-grid pitch, streaming invariance."""
import ctypes as C
import json
import math
import os
from pathlib import Path
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[1]
SRC=ROOT/"modules/pedal-effects/tnmschn-ep.c"
SPEC=json.loads(SRC.with_suffix(".json").read_text())
D=[144,1,45,35,60,55,15,0,55]+[0]*7
S=C.c_uint8*SPEC["state_bytes"]
P=C.c_uint8*16
FS=1<<23

def render(fn,s,p,x,n):
    out=[]
    for i in range(0,len(x),n*2):
        chunk=x[i:i+n*2]
        a=(C.c_int32*len(chunk))(*chunk)
        fn(s,P(*p),a,len(a)//2)
        out.extend(a)
    return out

def signal(hz,frames=24000):
    return [v for i in range(frames) for v in [int(FS*.15*sum(math.sin(2*math.pi*f*i/48000) for f in hz))]*2]

def rms(a):
    return math.sqrt(sum(x*x for x in a)/len(a))

def power(a,f):
    w=2*math.pi*f/48000
    re=sum(v*math.cos(w*i) for i,v in enumerate(a))
    im=sum(v*math.sin(w*i) for i,v in enumerate(a))
    return re*re+im*im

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
        assert render(fn,S(),D,[0]*8192,8)==[0]*8192
        x=signal([113.7,169.6])
        s,t=S(),S()
        a=render(fn,s,D,x,8)
        assert a==render(fn,t,D,x,16) and bytes(s)==bytes(t)
        assert rms(a[-9600:])>1000
        assert all(a[i]==a[i+1] for i in range(0,len(a),2))
        assert all(-8*FS<=v<8*FS for v in a)
        mono=a[-24000::2]
        for hz in (113.7,169.6):
            assert power(mono,hz)>4*power(mono,hz*1.08),(hz,power(mono,hz))
        p=D.copy();p[4]=0
        s,t=S(),S()
        z=signal([219.3])
        render(fn,s,D,z,8);render(fn,t,p,z,16)
        tail=render(fn,s,D,[0]*96000,8)
        direct=render(fn,t,p,[0]*96000,16)
        assert rms(tail[9600:19200])>5*rms(direct[9600:19200])
        assert rms(tail[-9600:])<rms(tail[9600:19200])*.30
        print("EPIANO tail RMS vs RING=0:",round(rms(tail[9600:19200])),round(rms(direct[9600:19200])))
        # Onset-dependent harmonic voicing must alter output.
        bright=D.copy();bright[2]=100;bright[3]=100
        dark=D.copy();dark[2]=0;dark[3]=0
        assert render(fn,S(),bright,z[:9600],8)!=render(fn,S(),dark,z[:9600],8)
        # Exact unprocessed stereo when wet is muted, even while the bank runs.
        p=D.copy();p[7]=61;p[8]=0
        raw=[v for i in range(4096) for v in [i*1000-2048000,2000000-i*977]]
        assert render(fn,S(),p,raw,8)==raw
        # Automation and both slice lengths; includes extreme decay,
        # bell, bark, ring and treble settings.
        s,t=S(),S()
        for k in range(0,4800,32):
            p=D.copy();d=100+10*((k//32)%191);p[0]=d&255;p[1]=d>>8
            p[2:7]=[((k//32)*i)%101 for i in (3,7,11,13,17)]
            a=render(fn,s,p,x[k:k+32],8)
            assert a==render(fn,t,p,x[k:k+32],16)
        assert bytes(s)==bytes(t)
        print("TNMSCHN EP: silence, two off-grid tones, ring decay, dry unity, DMA8/16 and modulation OK")
