"""TNMSCHN COMB: host/PI32 streaming and resonator regressions."""
import ctypes as C
import json
import math
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

ROOT=Path(__file__).resolve().parents[1]
SRC=ROOT/"modules/pedal-effects/tnmschn-comb.c"
SPEC=json.loads(SRC.with_suffix(".json").read_text())
P=C.c_uint8*16
FS=1<<23
D=[0,30,0,0,65,0,49,0,0,0,14,70,12,85,20,0]

def configure(fn):
    fn.argtypes=[C.c_void_p,C.POINTER(C.c_uint8),C.POINTER(C.c_int32),C.c_uint]
    fn.restype=None
    return fn

def params(**kw):
    p=D.copy()
    keys={"wave":0,"color":1,"sub":2,"up":3,"tone":4,"dry":5,"wet":6,
          "flatten":7,"q":10,"comb":11,"tune":12,"feedback":13,"damp":14,"polarity":15}
    for k,v in kw.items():
        if k=="attack":
            p[8],p[9]=v&255,v>>8
        else: p[keys[k]]=v
    return p

def call(fn,s,p,x):
    a=(C.c_int32*len(x))(*x)
    fn(s,P(*p),a,len(a)//2)
    return list(a)

def render(fn,s,p,x,n):
    out=[]
    for i in range(0,len(x),n*2):
        out.extend(call(fn,s,p,x[i:i+n*2]))
    return out

def rms(x):
    return math.sqrt(sum(v*v for v in x)/len(x))

def signal(frames,freq=80):
    return [v for i in range(frames) for v in [int(.08*FS*math.sin(2*math.pi*freq*i/48000))]*2]

def verify(fn,State):
    x=signal(9600,113.137)
    for tune in (0,12,24):
        for polarity in (0,1):
            p=params(tune=tune,polarity=polarity,feedback=100,damp=0)
            s,t=State(),State()
            a=render(fn,s,p,x,8)
            assert a==render(fn,t,p,x,16) and bytes(s)==bytes(t)
            assert rms(a)>1000 and all(-8*FS<=v<8*FS for v in a)
            assert all(a[i]==a[i+1] for i in range(0,len(a),2))
            assert render(fn,State(),p,[0]*2048,8)==[0]*2048
            # Verify every packed ring lies within its allocated storage and
            # its fractional delay represents the intended tuning.
            used=0
            for j in range(24):
                base,capacity,pos,delay,frac,low,target=struct.unpack_from("<4I3f",bytes(s),1288+28*j)
                assert base==used and pos<capacity and 1<=delay<capacity-1
                want=300*2**(-j/6-(tune-12)/12)
                assert abs(delay+frac-want)<.01,(j,tune,delay,frac,want)
                used+=capacity
            assert used<=5248
    # Matched fundamental and high feedback must create a lasting tail.
    tails=[]
    for amount in (0,100):
        p=params(comb=amount,feedback=98,damp=0)
        s=State()
        render(fn,s,p,signal(12000),16)
        tail=render(fn,s,p,[0]*48000,16)
        tails.append(rms(tail[-4800:]))
    assert tails[1]>max(100,20*tails[0]),tails
    # Changing tuning, polarity, mix, attack and Q during a stream must
    # produce exactly the same samples at DMA8 and DMA16.
    s,t=State(),State()
    for i in range(0,len(x),32):
        p=params(tune=(i//32)%25,feedback=98,polarity=(i//512)&1,
                 comb=0 if i%1024<256 else 100,q=4+(i//32)%37,attack=50)
        a=render(fn,s,p,x[i:i+32],8)
        assert a==render(fn,t,p,x[i:i+32],16)
    assert bytes(s)==bytes(t)
    # Disabling the resonator invalidates all old delay samples; turning it
    # back on after the input has gone silent must never resurrect a tail.
    s=State(); p=params(comb=100,feedback=100,damp=0)
    render(fn,s,p,x,16)
    p[11]=0
    render(fn,s,p,[0]*192000,16)
    p[11]=100
    tail=render(fn,s,p,[0]*96000,16)
    assert max(map(abs,tail))<50,max(map(abs,tail))
    print("TNMSCHN COMB: tuning/ring bounds, both polarities, tail RMS",tails,
          "DMA8/16, live edits, silence and stale-history rejection OK",flush=True)

def build(source,lib):
    subprocess.run([os.environ.get("CC","cc"),"-std=c11","-O2","-Wall","-Wextra","-Werror",
        "-ffp-contract=off","-shared","-fPIC","-DLLFX_HEADROOM=1","-DLLFX_SAMPLE_RATE=48000",
        "-I"+str(ROOT/"sdk/llfx"),str(source),"-o",str(lib)],check=True)
    return configure(C.CDLL(str(lib)).llfx_process)

def parity(fn,State,alpha):
    x=signal(9600,113.137)
    for wave in range(4):
        for q in (4,14,40):
            for attack in (0,100):
                p=params(wave=wave,q=q,attack=attack,comb=0,flatten=80,sub=40,up=40)
                old=p[:10]+[0,0,0,12,q,0]
                a=render(fn,State(),p,x,8)
                b=render(alpha,C.create_string_buffer(1288),old,x,16)
                assert a==b,(wave,q,attack)
    print("TNMSCHN COMB: exact ALPHA parity at COMB=0",flush=True)

def profile(proc,State):
    for amount in (0,70,100):
        p=params(comb=amount,feedback=100,flatten=100,sub=100,up=100,attack=100,q=4)
        s=State()
        peak=0
        for i in range(0,4096,8):
            proc.instructions.value=0
            x=signal(8,80) if i==0 else [int(.1*FS*math.sin(2*math.pi*80*(i+j//2)/48000)) for j in range(16)]
            call(proc,s,p,x)
            if i>=1024: peak=max(peak,proc.instructions.value)
        print("PI32 peak instructions/8 frames, COMB",amount,":",peak,flush=True)

if __name__=="__main__":
    with tempfile.TemporaryDirectory() as tmp:
        work=Path(tmp)
        fn=build(SRC,work/"host.so")
        State=C.c_uint32*(SPEC["state_bytes"]//4)
        verify(fn,State)
        parity(fn,State,build(SRC.with_name("tonmaschine.c"),work/"alpha.so"))
        if len(sys.argv)>1:
            from latency_modules import module
            proc,Native=module(sys.argv[1],work/"native",count_instructions=True)
            configure(proc)
            verify(proc,Native)
            profile(proc,Native)
