"""Run the firmware loader, GPIO and audio path with modeled peripherals."""
import ctypes as ct
from functools import lru_cache
from hashlib import sha256
import json
from math import sin, cos, tau, hypot
from pathlib import Path
import struct
import sys
import tempfile
import traceback
from pi32_model import translate

pedal = ct.CDLL(str(Path("build/host/m5-pedal.so").resolve()))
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
    dest = (ct.c_int32*4)()
    pedal.model_state(slot,dest)
    return list(dest)


def capture(voices):
    # Independent bit-exact specification, including channel ordering and both filters.
    def div(x, y):
        return x//y if x >= 0 else -((-x)//y)
    def reference(samples, voice, params, history):
        gain, treble, level = params
        expected = []
        for i, sample in enumerate(samples):
            c = i%2
            x = sample >> 5
            history[c] += (x-history[c]) >> 6
            wet = (x-history[c]) * (64+voice*gain) >> 6
            if wet > 65536: wet = 65536+((wet-65536)>>2)
            if wet < -65536: wet = -65536+((wet+65536)>>2)
            mixed = div(x*(100-gain)+max(-131072,min(131072,wet))*gain,100)
            history[2+c] += (mixed-history[2+c]) >> 2
            bright = history[2+c] + div((mixed-history[2+c])*treble,50)
            expected.append(max(-8388608,min(8388607,div(bright*level,50)*32)))
        return expected
    slots = [(v, [pedal.model_value(i,j) for j in range(3)], state(i))
             for i, v in enumerate(voices)]
    data = bytearray()
    for b in range(64):
        samples = [int(a*sin(tau*f*(16*b+n)/48000)) for n in range(16)
                   for a,f in [(2300000, 375), (900000, 4875)]]
        expected = samples
        for voice, params, history in slots:
            expected = reference(expected, voice, params, history)
        actual = block(samples)
        assert actual == expected, (b, actual[:4], expected[:4])
        data.extend(struct.pack("<32i",*actual))
    for i, (_, _, history) in enumerate(slots):
        assert history == state(i)
    return sha256(data).hexdigest()


def spectrum(hz):
    samples = []
    for b in range(128):
        signal = [int(1600000*sin(tau*hz*(b*16+j)/48000)) for j in range(16)]
        out = block([v for sample in signal for v in (sample, sample)])
        if b >= 64: samples.extend(out[::2])
    def magnitude(k):
        t = tau*hz*k/48000
        return hypot(sum(x*cos(i*t) for i,x in enumerate(samples)),
                     sum(x*sin(i*t) for i,x in enumerate(samples))) / (len(samples)/2)
    return magnitude(1), magnitude(3)


def parameters():
    set_param = pedal.model_parameter
    pedal.model_screen(b"Klon Drive", b"1  Active", b"Gain 45")
    set_param(0, 0)
    clean, third = spectrum(375)
    set_param(0, 100)
    driven, drive_third = spectrum(375)
    assert drive_third/driven > .05 and third/clean < .001
    set_param(0, 0)
    set_param(1, 0)
    low_dark, _ = spectrum(375)
    high_dark, _ = spectrum(6000)
    set_param(1, 100)
    low_bright, _ = spectrum(375)
    high_bright, _ = spectrum(6000)
    assert high_bright/high_dark > 3 and low_bright/low_dark < 1.1
    set_param(1, 50)
    set_param(2, 25)
    quiet, _ = spectrum(375)
    set_param(2, 0)
    assert spectrum(375) == (0,0) and abs(quiet/clean - .5) < .001
    set_param(2, 50)
    pedal.model_screen(b"Klon Drive", b"1  Active", b"Output 50")
    return dict(third_percent=[100*third/clean,100*drive_third/driven],
                treble_ratio_375Hz=low_bright/low_dark, treble_ratio_6kHz=high_bright/high_dark,
                half_output=quiet/clean)


def independent():
    assert pedal.model_shared() and pedal.model_split() and pedal.model_mask() == 3
    a = state(0)
    assert state(1) == [0]*4
    pedal.model_parameter(2, 0)
    assert pedal.model_value(0,2) == 50
    # The dry first arm at Gain 0, Treble 50 and the silent second arm mix equally.
    source = [32000,-64000]*16
    assert block(source) == [v//2 for v in source]
    assert state(0) != a
    pedal.model_foot(8)
    pedal.model_screen(b"Klon Drive", b"2  Bypassed", b"Output 0")
    b = state(1)
    a = state(0)
    assert block(source) == source and state(1) == b and state(0) != a
    pedal.model_foot(4)
    pedal.model_foot(8)
    assert pedal.model_mask() == 0
    packed = [0xffffff,0x800000,0x7fffff,0xff0001]*8
    assert block(packed) == [((x+0x800000)%0x1000000)-0x800000 for x in packed]
    pedal.model_foot(8)
    pedal.model_parameter(2,0)
    pedal.model_foot(4)
    pedal.model_foot(8)
    assert pedal.model_mask() == 3 and pedal.model_value(1,2) == 0
    pedal.model_tuner()
    pedal.model_cpu_screen()
    return "PASS"


for command in sys.stdin:
    op, *args = command.strip().split()
    if op == "wire":
        msg = bytes.fromhex(args[0])
        reply = (ct.c_ubyte*64)()
        n = pedal.model_wire(msg, len(msg), reply)
        result = bytes(reply[:n]).hex()
    elif op == "signal": result = capture([int(v) for v in args])
    elif op == "serial":
        assert not pedal.model_split() and not pedal.model_shared() and pedal.model_mask() == 3
        pedal.model_foot(4)
        pedal.model_parameter(2,50)
        result = capture([20,12])
    elif op == "params": result = parameters()
    elif op == "pair": result = independent()
    elif op == "snapshot":
        result = [state(0), pedal.model_mask(), [pedal.model_value(0,i) for i in range(3)]]
    else: raise ValueError(op)
    print(json.dumps(result), flush=True)
