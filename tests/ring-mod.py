"""RING MOD: host and native PI32 regressions."""
import ctypes as C
import json
import math
import os
from pathlib import Path
import random
import subprocess
import sys
import tempfile

ROOT=Path(__file__).resolve().parents[1]
SRC=ROOT/"modules/pedal-effects/ring-mod.c"
SPEC=json.loads(SRC.with_suffix(".json").read_text())
P=C.c_uint8*44
FS=1<<23
D=[p["default"] for p in SPEC["parameters"]]
FIELDS={p["name"].lower().replace(" ","_"):i for i,p in enumerate(SPEC["parameters"])}

def params(**kw):
    p=D.copy()
    for k,v in kw.items(): p[FIELDS[k]]=v
    return P(*p)

def call(fn,s,p,x):
    a=(C.c_int32*len(x))(*x)
    fn(s,p,a,len(x)//2)
    return list(a)

def render(fn,s,p,x,n=16):
    out=[]
    for i in range(0,len(x),2*n):
        out.extend(call(fn,s,p,x[i:i+2*n]))
    return out

def tone(f,n,amp=.25):
    return [int(FS*amp*math.sin(2*math.pi*f*i/48000)) for i in range(n)]

def paired(x):
    return [v for a in x for v in (a,a)]

def spectral(x,f):
    w=2*math.pi*f/48000
    a=sum(v*math.sin(i*w) for i,v in enumerate(x))
    b=sum(v*math.cos(i*w) for i,v in enumerate(x))
    return 2*math.hypot(a,b)/(len(x)*FS)

def verify(fn,State):
    rng=random.Random(921)
    x=[rng.randrange(-FS,FS) for _ in range(4096)]
    assert render(fn,State(),params(mix=0),x)==x
    assert render(fn,State(),params(),[0]*1024)==[0]*1024
    # Sine ring modulation: sum and difference sidebands, no original tone.
    f=.1*40000**(174/240)
    y=render(fn,State(),params(mix=100),paired(tone(1000,8192)))[::2]
    assert spectral(y,1000-f)>.08 and spectral(y,1000+f)>.08
    assert spectral(y,1000)<.02
    one=[v for a in tone(731,1024) for v in (a,0)]
    y=render(fn,State(),params(mix=100,stereo=1,spread=12),one)
    assert max(map(abs,y[1::2]))==0 and max(map(abs,y[::2]))>1000
    y=render(fn,State(),params(mix=100,stereo=0,spread=12),one)
    assert y[::2]==y[1::2]
    source=paired(tone(731,2048))
    y=render(fn,State(),params(mix=100,stereo=1,spread=0),source)
    assert y[::2]==y[1::2]
    y=render(fn,State(),params(mix=100,stereo=1,spread=12),source)
    assert y[::2]!=y[1::2]
    # All carrier shapes and LFO shapes; independent of 8/16 frame slices.
    waves=[]
    for wave in range(5):
        a,b=State(),State()
        p=params(wave=wave,spread=12,stereo=1,depth=100,lfo_wave=wave,
                 rate=100,env=200,env_decay=0,mix=100)
        y=render(fn,a,p,x,8)
        assert y==render(fn,b,p,x,16) and bytes(a)==bytes(b)
        assert max(map(abs,y))<2*FS
        waves.append(y)
    assert all(waves[i]!=waves[j] for i in range(5) for j in range(i))
    # ENV release: same loud attack and low-amplitude probe, with short vs long decay.
    def crossings(decay):
        p=params(freq=150,mix=100,env=200,env_decay=decay)
        s=State()
        render(fn,s,p,[FS//2]*48000)
        y=render(fn,s,p,[FS//1000]*19200)[::2][4800:]
        return sum(a<=0<b for a,b in zip(y,y[1:]))
    fast,slow=crossings(0),crossings(100)
    assert slow>fast*1.35,(fast,slow)
    # DAMP suppresses high-frequency wet signal without affecting dry.
    def energy(d):
        y=render(fn,State(),params(freq=240,mix=100,damp=d),[FS//4]*4096)
        return sum(v*v for v in y[512:])
    assert energy(100)<energy(0)*.2
    # Realtime parameter edits, including enabling/disabling the second carrier.
    a,b=State(),State()
    for i in range(0,len(x),32):
        p=params(freq=(i//32)%241,spread=(i//64)%13,stereo=(i//128)&1,
                 wave=(i//64)%5,env=(i//32)%201,depth=100,mix=100)
        assert render(fn,a,p,x[i:i+32],8)==render(fn,b,p,x[i:i+32],16)
    assert bytes(a)==bytes(b)
    s=State()
    p=params(damp=100,spread=12,env=200,mix=100)
    render(fn,s,p,x)
    p[16]=1
    assert call(fn,s,p,[0]*16)==[0]*16
    print("RING MOD: sidebands, dry unity, stereo/mono, five waves, ENV DECAY, damping, live edits and reset OK",flush=True)

def profile(fn,State):
    for stereo in (0,1):
        for spread in (0,12):
            peak=0
            for wave in range(5):
                s=State()
                p=params(freq=240,spread=spread,stereo=stereo,depth=100,
                         env=200,env_decay=0,rate=100,wave=wave,lfo_wave=4,mix=100,damp=100)
                for _ in range(256):
                    fn.instructions.value=0
                    call(fn,s,p,[FS//4,-FS//8]*8)
                    peak=max(peak,fn.instructions.value)
            print("PI32 peak instructions/8 frames",stereo,spread,peak,flush=True)

if __name__=="__main__":
    with tempfile.TemporaryDirectory() as tmp:
        work=Path(tmp); lib=work/"host.so"
        subprocess.run([os.environ.get("CC","cc"),"-std=c11","-O2","-Wall","-Wextra","-Werror",
                        "-ffp-contract=off","-shared","-fPIC","-DLLFX_HEADROOM=1","-DLLFX_SAMPLE_RATE=48000",
                        "-I"+str(ROOT/"sdk/llfx"),str(SRC),"-o",str(lib)],check=True)
        host=C.CDLL(str(lib)).llfx_process
        verify(host,C.c_uint32*(SPEC["state_bytes"]//4))
        if len(sys.argv)>1:
            from latency_modules import module
            proc,State=module(sys.argv[1],work/"native",count_instructions=True)
            verify(proc,State)
            profile(proc,State)
