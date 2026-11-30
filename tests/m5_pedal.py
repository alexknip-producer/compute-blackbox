"""Run the firmware loader, GPIO and audio path with modeled peripherals."""
import ctypes as ct
from functools import lru_cache
from hashlib import sha256
import json
from math import sin, tau
from pathlib import Path
import cmath
import sys
import os
import tempfile
import traceback
from pi32_model import translate

pedal = ct.CDLL(str(Path(os.environ.get("PEDAL_MODEL", "build/host/m5-pedal-" + os.environ.get("DMA_FRAMES", "16") + ".so")).resolve()))
root = tempfile.TemporaryDirectory()
bind_type = ct.CFUNCTYPE(ct.c_void_p, ct.c_void_p, ct.c_uint, ct.c_uint)
block_type = ct.c_int32 * 32


@lru_cache(maxsize=None)
def native(code, entry):
    work = Path(root.name)/sha256(code).hexdigest()
    work.mkdir()
    return translate(code, entry, work)


@bind_type
def bind(address, size, entry):
    try:
        lib = native(ct.string_at(address, size), entry)
        return ct.cast(lib.process, ct.c_void_p).value
    except Exception:
        traceback.print_exc()
        raise SystemExit(1)


pedal.model_init(bind)
pedal.model_cpu()


def block(data):
    out = block_type()
    pedal.model_block(block_type(*data), out)
    return list(out)


def state(slot):
    dest = ct.create_string_buffer(512)
    pedal.model_state(slot,dest)
    return sha256(dest.raw).hexdigest()


def settle():
    for _ in range(400): block([0]*32)


def response(hz, amplitude):
    # Coherent stereo sine. Resolve fundamental amplitude AND phase.
    total = 1024
    phase = tau*hz/48000
    bins = [0j, 0j]
    for i in range(0,total*3,16):
        dry = [round(amplitude*sin((i+j)*phase)) for j in range(16)]
        y = block([v for x in dry for v in (x,0)])
        assert y[1::2] == [0]*16
        if i >= 2*total:
            for j, v in enumerate(y[::2]):
                for k,h in enumerate((1,3)):
                    bins[k] += v*cmath.exp(-1j*h*(i+j)*phase)
    return [z*(2j/(amplitude*total)) for z in bins]


def ac(hz, gain, treble, level):
    # Independent AC analysis using complex component impedances (kOhms).
    # Nodal elimination at the diode, C10 junction and FF2 wiper includes
    # their mutual loading. At infinitesimal drive the antiparallel pair
    # has incremental resistance Vt/(2 Is).
    from math import tan, pi
    s = 2j*48000*tan(pi*hz/48000)
    def cap(uf): return 1000/(s*uf)
    def par(*zs): return 1/sum(1/z for z in zs)
    x = 1000/(1010+cap(.1))
    top, bot = gain*100, (1-gain)*100
    za, zb = par(10,cap(.068))+top, 1.5+par(15,cap(1))
    load = par(za,zb)
    node = x*load/(cap(.1)+load)
    ff1 = node*par(15,cap(1))/zb/15
    amp = node*top/za*(1+par(422,cap(.00039))/(bot+2+par(15,cap(.082))))
    gf = par(1.5,1+cap(.39))
    feed = x*gf/(gf+par(5.1,cap(.068)))
    feed_z = par(gf,par(5.1,cap(.068)))+top
    wiper_z = 0 if not bot else par(bot,27,12+cap(.027),feed_z)
    wiper = feed*wiper_z/feed_z
    zlink = 22+cap(.0022)
    zdrive = 1+cap(1)
    rdiode = .02585/.030
    drive_open = amp*rdiode/(rdiode+zdrive)
    drive_z = par(rdiode,zdrive)+cap(1)
    junc = (drive_open/drive_z+wiper/(wiper_z+zlink))*par(47,drive_z,wiper_z+zlink)
    wiper -= wiper_z*(wiper-junc)/(wiper_z+zlink)
    summer = par(392,cap(.00082))*(ff1+junc/47+wiper/27+wiper/(12+cap(.027)))
    gi, gf = 1/(1.8+10*(1-treble)), 1/(4.7+10*treble)
    tone = ((gi+gf)*.01 + (.01+gi)/cap(.0039))/((gi+gf)*.01 + (.01+gf)/cap(.0039))
    loaded = par(10*level,100) if level else 0
    return summer*tone*loaded/(10.56-10*level+loaded+cap(4.7))


def parameters():
    setp = pedal.model_parameter
    pedal.model_screen(b"KENTAUR / DRIVE", b"1  Active", b"GAIN 45")
    pedal.model_halves()
    worst = 0
    for gain, tone in [(0,0),(45,50),(100,100)]:
        setp(0,gain)
        setp(1,tone)
        settle()
        for hz in (93.75,750,6000):
            main,_ = response(hz,256)
            expected = ac(hz,gain/100,tone/100,.5)
            error = abs(main-expected)/abs(expected)
            worst = max(worst,error)
            assert error < .035, (gain,tone,hz,main,expected,error)
    setp(1,50)
    setp(2,15)
    settle()
    main,third = response(375,700000)
    assert abs(third/main) > .03
    setp(2,0)
    settle()
    assert response(375,1600000) == [0,0]
    setp(3,0)
    settle()
    rails = [-8388608,8388607,-1,1]*8
    assert block(rails) == rails
    return dict(max_complex_response_error=worst, third_harmonic_ratio=abs(third/main))


def independent():
    pedal.model_halves()
    assert pedal.model_shared() and pedal.model_split() and pedal.model_mask() == 3
    assert pedal.model_value(0,3) == 0 and pedal.model_value(1,3) == 100
    pedal.model_parameter(2,0)
    settle()
    source = [32000,-64000]*16
    assert block(source) == [v//2 for v in source]
    pedal.model_foot(8)
    pedal.model_screen(b"KENTAUR / DRIVE", b"2  Bypassed", b"LEVEL 0")
    paused = state(1)
    assert block(source) == source and state(1) == paused
    pedal.model_foot(4)
    pedal.model_foot(8)
    assert pedal.model_mask() == 0
    packed = [0xffffff,0x800000,0x7fffff,0xff0001]*8
    assert block(packed) == [((x+0x800000)%0x1000000)-0x800000 for x in packed]
    pedal.model_foot(8)
    pedal.model_parameter(3,100)
    pedal.model_foot(4)
    pedal.model_foot(8)
    settle()
    pedal.model_tuner()
    pedal.model_cpu_screen()
    return "PASS"


for command in sys.stdin:
    op, *args = command.strip().split()
    if op == "wire":
        msg = bytes.fromhex(args[0])
        reply = (ct.c_ubyte*192)()
        n = pedal.model_wire(msg, len(msg), reply)
        result = bytes(reply[:n]).hex()
    elif op == "damage":
        pedal.model_damage()
        result = True
    elif op == "readfail":
        pedal.model_read_failure(int(args[0]))
        result = True
    elif op == "cold":
        pedal.model_cold()
        result = pedal.model_mask()
    elif op == "coldplay":
        pedal.model_screen(b"KENTAUR / DRIVE", b"1  Active", b"GAIN 45")
        assert [pedal.model_value(0,i) for i in range(4)] == [45,50,50,100]
        dry = [-8388608,8388607] * 16
        assert block(dry) != dry
        pedal.model_parameter(0, 60)
        pedal.model_foot(8)
        assert pedal.model_mask() == 0 and block(dry) == dry
        pedal.model_foot(8)
        pedal.model_tuner()
        result = True
    elif op == "fold":
        # Exercise every segment of the published native curve, both stereo channels.
        for batch in range(8):
            x = [-8388608 + (batch*32+i)*65536 + 30171 for i in range(32)]
            expected = [round(0.75*8388607*sin(0.75*tau*v/8388608)) for v in x]
            assert max(abs(a-b) for a,b in zip(block(x), expected)) < 1200
        pedal.model_parameter(0, 0)
        assert block(x) == x
        result = True
    elif op == "raw":
        dry = [-8388608,8388607,-1,1]*8
        assert not pedal.model_mask() and block(dry) == dry
        result = True
    elif op == "probe":
        assert block([10000]*32) == [5000]*32
        for i,v in enumerate([75,20,30]): pedal.model_parameter(i,v)
        result = True
    elif op == "migrate":
        assert [pedal.model_value(0,i) for i in range(4)] == [75,20,30,100]
        result = True
    elif op == "drive":
        assert block([10000]*32) != [5000]*32
        result = True
    elif op == "serial":
        pedal.model_halves()
        assert not pedal.model_split() and pedal.model_shared() and pedal.model_mask() == 3
        settle()
        assert block([1234]*32) == [0]*32  # Second slot LEVEL is still zero.
        result = "PASS"
    elif op == "params": result = parameters()
    elif op == "pair": result = independent()
    elif op == "snapshot":
        result = [state(0), pedal.model_mask(), [pedal.model_value(0,i) for i in range(4)]]
    else: raise ValueError(op)
    print(json.dumps(result), flush=True)
