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
FIELDS=("spacing","decay","yah","smooth","depth","direction","sens","attack","release","level","mix")

def params(**kw):
    p=P()
    offset=0
    for name,desc in zip(FIELDS,SPEC["parameters"]):
        value=kw.get(name,desc["default"])
        p[offset]=value & 255
        if desc["bits"]==16:
            p[offset+1]=value>>8
        offset+=desc["bits"]//8
    p[16]=kw.get("reset",0)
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
            p=params(spacing=spacing,yah=yah,decay=decay,depth=0,level=24,mix=100)
            amp=200000
            src=[amp,0]+[0]*8190
            y=render(fn,State(),p,src)
            expected=[0.0]*4096
            weights=[math.cos(2*math.pi*i*(yah/10)/16)*(1-i/16)**(decay/100) for i in range(16)]
            trim=.98/sum(map(abs,weights))
            for i,weight in enumerate(weights):
                expected[i*spacing]+=amp*trim*weight
            assert y[::2]==y[1::2]
            err=max(abs(a-b) for a,b in zip(y[::2],expected))
            assert err<50,(spacing,yah,decay,err)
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

def dominant(weights,spacing):
    # The sparse FIR repeats every fs/spacing. Search the first half period.
    bins=400
    def power(k):
        phase=math.pi*k/bins
        re=sum(w*math.cos(phase*i) for i,w in enumerate(weights))
        im=sum(w*math.sin(phase*i) for i,w in enumerate(weights))
        return re*re+im*im
    return max(range(bins+1),key=power)*24000/(bins*spacing)

def verify_sweeps(fn,State):
    levels=(-40,-30,-20,-10,0)
    bank=SPEC["micro_presets"]
    assert bank[0]["values"]==[p["default"] for p in SPEC["parameters"]]
    for patch in bank:
        settings=dict(zip(FIELDS,patch["values"]))
        spacing=settings["spacing"]
        p=params(**{**settings,"mix":100})
        peaks=[]
        for db in levels:
            amp=round((FS-1)*10**(db/20))
            s=State()
            # Start from rest and settle both attack and position filters.
            frames=48*max(30,14*(settings["attack"]+settings["smooth"]))
            for _ in range((frames+15)//16):
                call(fn,s,p,[amp,amp]*16)
            other=State.from_buffer_copy(s)
            # Equal magnitudes leave the detector trajectory identical.
            # Subtract the outputs to recover the FIR under this excitation.
            probe=[amp,amp]*(15*spacing+1)
            ref=render(fn,s,p,probe)
            probe[0]=-amp
            response=render(fn,other,p,probe)
            taps=[(a-b)/(2*amp) for a,b in zip(ref[::2*spacing],response[::2*spacing])]
            slope=2**(.05*settings["sens"])
            env=slope*amp/(FS+(slope-1)*amp)
            pos=settings["yah"]/10+(1-2*settings["direction"])*settings["depth"]*.1*env
            pos=max(0,min(15,pos))
            weights=[math.cos(2*math.pi*i*pos/16)*(1-i/16)**(settings["decay"]/100) for i in range(16)]
            norm=sum(map(abs,weights))
            assert max(abs(w-.98*v/norm) for w,v in zip(taps,weights))<.002,(patch["name"],db)
            assert abs(sum(map(abs,taps))-.98)<.003
            peaks.append(round(dominant(taps,spacing)))
        print(patch["name"],"principal peaks (Hz) at -40/-30/-20/-10/0 dBFS:",*peaks,flush=True)
        if patch["name"]=="Synth Wah":
            assert all(b-a>75 for a,b in zip(peaks,peaks[1:])),peaks
        elif patch["name"]=="Bass Drop":
            assert all(a>b for a,b in zip(peaks,peaks[1:])),peaks
        elif patch["name"]=="Foldback":
            assert peaks[0]<peaks[1]<peaks[2]>peaks[3]>peaks[4],peaks
        elif patch["name"]=="Manual Yah":
            assert len(set(peaks))==1,peaks

    # Full-scale, opposite-polarity and rapidly edited input and controls.
    rng=random.Random(44)
    s=State()
    for block in range(1000):
        settings=dict(zip(FIELDS,bank[(block//32)%len(bank)]["values"]))
        y=call(fn,s,params(**settings),[rng.choice((-FS,FS-1)) for _ in range(32)])
        assert max(map(abs,y))<=FS

def verify_timing(fn,State):
    p=params(mix=100)
    step=p[0]
    taper=(1-1/16)**(int.from_bytes(bytes(p[1:3]),"little")*.01)
    def position(s,amp):
        # Recover w1 and w0 at the *same* instant during the sweep.
        # Each probe has identical absolute samples, including the sign flip.
        probe=[amp,amp]*(step+1)
        def last(samples):
            return render(fn,State.from_buffer_copy(s),p,samples)[-2]
        ref=last(probe)
        def tap(frame):
            x=probe.copy()
            x[frame*2]=-amp
            return ref-last(x)
        cosine=tap(0)/(taper*tap(step))
        return 16*math.acos(min(1,max(-1,cosine)))/(2*math.pi)

    s=State()
    quiet,loud=FS//100,FS-1
    render(fn,s,p,[quiet,quiet]*4800)
    low=position(s,quiet)
    render(fn,s,p,[loud,loud]*4800)
    high=position(s,loud)
    assert high-low>5
    def halfway(amp,start,stop,limit):
        for ms in range(1,limit+1):
            render(fn,s,p,[amp,amp]*48)
            if (position(s,amp)-(start+stop)/2)*(stop-start)>0:
                return ms
        raise AssertionError("detector did not cross midpoint")
    release=halfway(quiet,high,low,150)
    render(fn,s,p,[quiet,quiet]*48000)
    attack=halfway(loud,low,high,30)
    assert 4<=attack<=7 and 68<=release<=85,(attack,release)
    print(f"Synth Wah midpoint: opening {attack} ms, closing {release} ms",flush=True)

def profile(fn,State):
    for case in ("wah","manual","spacing edits"):
        s=State()
        p=params(depth=0 if case=="manual" else 61)
        costs=[]
        for block in range(6000):
            if case=="spacing edits" and block%32==0:
                p[0]=20 if p[0]==9 else 9
            mono=[int(.5*FS*math.sin(2*math.pi*220*(block*8+i)/48000)) for i in range(8)]
            fn.instructions.value=0
            call(fn,s,p,[sample for sample in mono for _ in range(2)])
            if block>=300:
                costs.append(fn.instructions.value)
        print(f"DAFILTER PI32 {case}, instructions/DMA8: {sum(costs)/len(costs):.0f} average, {max(costs)} peak",flush=True)

if __name__=="__main__":
    with tempfile.TemporaryDirectory() as tmp:
        work=Path(tmp); lib=work/"host.so"
        subprocess.run([os.environ.get("CC","cc"),"-std=c11","-O2","-Wall","-Wextra","-Werror",
                        "-ffp-contract=off","-shared","-fPIC","-DLLFX_HEADROOM=1","-DLLFX_SAMPLE_RATE=48000",
                        "-I"+str(ROOT/"sdk/llfx"),str(SRC),"-o",str(lib)],check=True)
        host=C.CDLL(str(lib)).llfx_process
        host_state=C.c_uint32*(SPEC["state_bytes"]//4)
        verify(host,host_state)
        verify_sweeps(host,host_state)
        verify_timing(host,host_state)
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
            verify_sweeps(proc,State)
            verify_timing(proc,State)
            profile(proc,State)
