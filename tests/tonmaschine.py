"""TONMASCHINE host smoke and streaming regressions."""
import ctypes as C
import json
import math
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT=Path(__file__).resolve().parents[1]
SRC=ROOT/"modules/pedal-effects/tonmaschine.c"
SPEC=json.loads(SRC.with_suffix(".json").read_text())
D=[0,30,0,0,65,0,49,0,0,0,0,0,0,12,14,0]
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
        flat=D.copy(); flat[7]=100
        assert render(fn,S(),flat,[0]*1024,8)==[0]*1024
        # A chord with two deliberately uneven components separated by
        # several bands; inspect the per-band amplitude control directly.
        chord=[v for i in range(24000) for v in [int(FS*(.16*math.sin(2*math.pi*113.137*i/48000)+.055*math.sin(2*math.pi*640*i/48000)))]*2]
        s,t=S(),S()
        wet=render(fn,s,flat,chord,8)
        assert wet==render(fn,t,flat,chord,16) and bytes(s)==bytes(t)
        class Band(C.Structure):
            _fields_=[(k,C.c_float) for k in ("z1","z2","env","inv","prev","ff","lift")]
        bands=(Band*24).from_buffer(s)
        a,b=bands[3],bands[18]
        raw_ratio=min(a.env,b.env)/max(a.env,b.env)
        ea,eb=a.env*(1+a.lift),b.env*(1+b.lift)
        leveled=min(ea,eb)/max(ea,eb)
        assert leveled>raw_ratio+.15, (raw_ratio,leveled)
        assert all(0<=band.lift<=3.001 for band in bands)
        quiet=[int(v*.0001) for v in chord]
        assert render(fn,S(),flat,quiet,8)==render(fn,S(),D,quiet,8)
        tail=render(fn,s,flat,[0]*96000,16)
        assert amp(tail[-960:])<50
        # Parameter motion must remain block-size independent and silence
        # must not be excited when a knob moves.
        s,t=S(),S()
        for k in range(0,3200,32):
            p=D.copy(); p[7]=(k//32)%101
            assert render(fn,s,p,chord[k:k+32],8)==render(fn,t,p,chord[k:k+32],16)
        assert bytes(s)==bytes(t)
        # Control-rate articulation, with all five orders and no dependence
        # on the DMA slice length. State layout is checked by the C assert.
        class Art(C.Structure):
            _fields_=[("gain",C.c_float),("shift_gain",C.c_float),
                      ("age",C.c_uint),("rank",C.c_uint)]
        def arts(state):
            return (Art*24).from_buffer(state,1060)
        def set_ms(p,offset,value):
            p[offset]=value&255; p[offset+1]=value>>8
        sustained=[v for i in range(48000) for v in [int(.08*FS*(math.sin(2*math.pi*113.137*i/48000)+math.sin(2*math.pi*640*i/48000)))]*2]
        for order in range(5):
            p=D.copy(); set_ms(p,8,100); set_ms(p,10,300); p[12]=order
            s,t=S(),S()
            a=render(fn,s,p,sustained[:9600],8)
            assert a==render(fn,t,p,sustained[:9600],16) and bytes(s)==bytes(t)
            lo,hi=arts(s)[3],arts(s)[18]
            if order==0: assert lo.gain>hi.gain+.15,(lo.gain,hi.gain)
            if order==1: assert hi.gain>lo.gain+.15,(lo.gain,hi.gain)
            if order==2: assert len({a.rank for a in arts(s) if a.age})>2
            render(fn,s,p,sustained[9600:],16)
            assert arts(s)[3].gain>.99 and arts(s)[18].gain>.99
            assert amp(render(fn,s,p,[0]*96000,16)[-960:])<50
            assert all(a.age==0 for a in arts(s))
        # Verify delayed attacks on actual wet output, not just state.
        p=D.copy(); set_ms(p,8,200); set_ms(p,10,0)
        onset=render(fn,S(),p,sustained[:9600],8)
        original=render(fn,S(),D,sustained[:9600],8)
        assert amp(onset)<.6*amp(original)
        # +12 maps band 6's analysis envelope to band 12's carrier;
        # -12 does the inverse. A semitone uses adjacent-band interpolation.
        uneven=[v for i in range(24000) for v in [int(FS*(.16*math.sin(2*math.pi*160*i/48000)+.025*math.sin(2*math.pi*320*i/48000)))]*2]
        for shift in (-12,-1,1,12):
            p=D.copy(); p[13]=shift+12
            s,t=S(),S()
            a=render(fn,s,p,uneven,8)
            assert a==render(fn,t,p,uneven,16) and bytes(s)==bytes(t)
            if shift==12: assert arts(s)[12].shift_gain>1.5,arts(s)[12].shift_gain
            if shift==-12: assert arts(s)[6].shift_gain<.7,arts(s)[6].shift_gain
            assert all(0<=a.shift_gain<=8.001 for a in arts(s))
            assert amp(render(fn,s,p,[0]*96000,16)[-960:])<50
        p=D.copy(); p[7]=100; set_ms(p,8,100); set_ms(p,10,300); p[12]=2; p[13]=24
        assert render(fn,S(),p,[0]*2048,8)==[0]*2048
        s,t=S(),S()
        for k in range(0,3200,32):
            p[13]=(k//32)%25; p[12]=(k//32)%5
            set_ms(p,8,(k//32)*5)
            assert render(fn,s,p,chord[k:k+32],8)==render(fn,t,p,chord[k:k+32],16)
        assert bytes(s)==bytes(t)
        # A wider Q=2 band admits more off-center energy than Q=20.
        probe=[v for i in range(24000) for v in [int(.08*FS*math.sin(2*math.pi*400*i/48000))]*2]
        ratios=[]
        for q in (4,14,40):
            p=D.copy(); p[14]=q
            s,t=S(),S()
            a=render(fn,s,p,probe,8)
            assert a==render(fn,t,p,probe,16) and bytes(s)==bytes(t)
            bands=(Band*24).from_buffer(s)
            ratios.append(bands[12].env/bands[14].env)
            assert amp(a)>1000
            assert amp(render(fn,s,p,[0]*192000,16)[-960:])<50
        assert ratios[0]>ratios[1]>ratios[2],ratios
        # Coefficients converge back to the exact default, even with live
        # changes while another 32 ms coefficient sweep is in flight.
        s,t=S(),S(); p=D.copy()
        render(fn,s,p,probe[:32],8); render(fn,t,p,probe[:32],16)
        coeff=bytes(s)[672:960]
        for k in range(0,3200,32):
            p[14]=4+(k//32)%37
            a=render(fn,s,p,probe[k:k+32],8)
            assert a==render(fn,t,p,probe[k:k+32],16)
            assert all(-8*FS<=v<8*FS for v in a)
        p[14]=14
        assert render(fn,s,p,probe[:9600],8)==render(fn,t,p,probe[:9600],16)
        assert bytes(s)==bytes(t) and bytes(s)[672:960]==coeff
        assert render(fn,S(),p,[0]*1024,8)==[0]*1024
        print("Q=2/7/20 off-center envelope ratios:",ratios)
        if len(sys.argv)>1:
            old=Path(tmp)/"v4.so"
            subprocess.run([os.environ.get("CC","cc"),"-std=c11","-O2","-ffp-contract=off","-shared","-fPIC",
                            "-DLLFX_HEADROOM=1","-I"+str(ROOT/"sdk/llfx"),sys.argv[1],"-o",str(old)],check=True)
            ref=C.CDLL(str(old)).llfx_process
            ref.argtypes=fn.argtypes; ref.restype=None
            for mode in range(4):
                p=D.copy(); p[0]=mode; p[2]=65; p[3]=45
                for flatten_value in (0,50,100):
                    p[7]=flatten_value
                    for active in (False,True):
                        p[13]=24 if active else 12; p[12]=2
                        set_ms(p,8,50 if active else 0); set_ms(p,10,50 if active else 0)
                        assert render(fn,S(),p,x,8)==render(ref,C.create_string_buffer(1476),p,x,8)
            print("Q=7: exact host parity with v4, including active articulation and shift")
        print("TNMSCHN: FLATTEN contrast",round(raw_ratio,3),"->",round(leveled,3),
              "; noise knee, decay, DMA8/16 and dry unity OK")
