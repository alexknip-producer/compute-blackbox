"""DAFILTER host and packaged PI32 tests."""
import ctypes as C
import json
import math
import os
from pathlib import Path
import random
import subprocess
import struct
import sys
import tempfile

ROOT=Path(__file__).resolve().parents[1]
SRC=ROOT/"modules/pedal-effects/dafilter.c"
SPEC=json.loads(SRC.with_suffix(".json").read_text())
P=C.c_uint8*44
FS=1<<23

def params(**kw):
    p=P(80,200,0,20,50,0,30,0,65,5,150,0,18,100)
    fields={"spacing":0,"decay":1,"yah":3,"smooth":4,"depth":6,"direction":7,
            "sens":8,"attack":9,"release":10,"level":12,"mix":13,"reset":16}
    for k,v in kw.items():
        i=fields[k]
        p[i]=v&255
        if k in ("decay","smooth","release"): p[i+1]=v>>8
    return p

def call(fn,s,p,x):
    a=(C.c_int32*len(x))(*x)
    fn(s,p,a,len(x)//2)
    return list(a)

def render(fn,s,p,x,n=16):
    out=[]
    for i in range(0,len(x),2*n): out.extend(call(fn,s,p,x[i:i+2*n]))
    return out

def verify(fn,State):
    rng=random.Random(606)
    x=[rng.randrange(-FS//4,FS//4) for _ in range(8192)]
    assert render(fn,State(),params(mix=0),x)==x
    assert render(fn,State(),params(),[0]*8192)==[0]*8192
    # Compare every impulse tap against the independent mathematical reference.
    for spacing in (0,1,80,150):
        for yah,decay in ((0,0),(20,200),(73,500),(80,0),(150,1200)):
            p=params(spacing=spacing,yah=yah,decay=decay,depth=0,level=24)
            amp=200000
            src=[amp,0]+[0]*8190
            y=render(fn,State(),p,src)
            expected=[0.0]*4096
            for i in range(16):
                expected[i*spacing]+=amp*math.cos(2*math.pi*i*(yah/10)/16)*(1-i/16)**(decay/100)
            assert y[::2]==y[1::2]
            err=max(abs(a-b) for a,b in zip(y[::2],expected))
            assert err<500,(spacing,yah,decay,err)
    # Right-only signal must remain silent when fully wet, matching Yah.
    assert render(fn,State(),params(mix=100),[0,FS//4]*1024)==[0]*2048
    p=params(depth=150,attack=1,release=10,spacing=150,level=48)
    a,b=State(),State()
    assert render(fn,a,p,x,8)==render(fn,b,p,x,16)
    assert bytes(a)==bytes(b)
    # Parameter changes should not depend on DMA block size.
    for k in range(0,len(x),32):
        p=params(spacing=(k//32)%151,yah=(k//32)%151,decay=(k*7)%1201,
                 depth=150,direction=(k//32)&1,sens=100,attack=1,release=10,
                 smooth=1,level=48,mix=(k//32)%101)
        assert render(fn,a,p,x[k:k+32],8)==render(fn,b,p,x[k:k+32],16)
    assert bytes(a)==bytes(b)
    # Confirm that envelope direction actually changes the audio.
    pulse=[FS//4,FS//4]*2048+[FS//1000,FS//1000]*2048
    up=render(fn,State(),params(depth=60,direction=0),pulse)
    down=render(fn,State(),params(depth=60,direction=1),pulse)
    manual=render(fn,State(),params(depth=0),pulse)
    assert up!=down and up!=manual and down!=manual
    # Reset invalidates all previously written history without clearing 9 KB in one block.
    s=State()
    p=params(depth=0,spacing=150)
    render(fn,s,p,x)
    p[16]=1
    assert call(fn,s,p,[0]*16)==[0]*16
    p[16]=0
    assert render(fn,s,p,[0]*8192)==[0]*8192
    print("DAFILTER: reference FIR, dry unity, mono wet, envelope, DMA8/16, live edits and reset OK",flush=True)

def profile(fn,State):
    s=State()
    peak=0
    p=params(depth=150,attack=1,release=10,smooth=1,sens=100,spacing=150)
    for k in range(192):
        p[0]=0 if (k//32)&1 else 150
        fn.instructions.value=0
        call(fn,s,p,[FS//4,-FS//8]*8)
        peak=max(peak,fn.instructions.value)
    print("DAFILTER PI32 peak instructions/8 frames",peak,flush=True)

if __name__=="__main__":
    with tempfile.TemporaryDirectory() as tmp:
        work=Path(tmp); lib=work/"host.so"
        subprocess.run([os.environ.get("CC","cc"),"-std=c11","-O2","-Wall","-Wextra","-Werror",
                        "-ffp-contract=off","-shared","-fPIC","-DLLFX_HEADROOM=1","-DLLFX_SAMPLE_RATE=48000",
                        "-I"+str(ROOT/"sdk/llfx"),str(SRC),"-o",str(lib)],check=True)
        host=C.CDLL(str(lib)).llfx_process
        verify(host,C.c_uint32*(SPEC["state_bytes"]//4))
        if len(sys.argv)>1:
            # The generic latency_modules loader only forwards host controls
            # for port 3; DAFILTER uses port 2 and also needs RESET at byte 16.
            from pi32_model import translate
            blob=Path(sys.argv[1]).read_bytes()
            assert blob[6]==4 and blob[33]==2
            size,code,entry=struct.unpack_from("<HHH",blob,26)
            size|=int.from_bytes(blob[38:40],"little")<<16
            capacity=(max(size,512)+15)&~15
            offset=(68+24*blob[32]+int.from_bytes(blob[64:68],"little")+15)&~15
            native=work/"native"
            native.mkdir()
            model=translate(blob[offset:offset+code],entry,native,capacity,44,count_instructions=True)
            proc=model.process
            proc.instructions=C.c_uint.in_dll(model,"instruction_count")
            State=C.c_uint8*capacity
            verify(proc,State)
            profile(proc,State)
