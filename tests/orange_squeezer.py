"""Measure the shipped Orange Squeezer entry at 48 kHz."""
import ctypes as ct
import math
from pathlib import Path
import sys
import tempfile

from latency_modules import module, call

with tempfile.TemporaryDirectory() as work:
    process, State = module(sys.argv[1] if len(sys.argv) > 1 else "web/modules/pedal-effects-v1/orange-squeezer.llfx", Path(work)/"model", True)
    source = [round(1800000*math.sin(2*math.pi*220*i/48000)) for i in range(16384)]
    def render(comp, volume, dry, size):
        state = State()
        params = (ct.c_uint8*16)(comp, volume, dry)
        pcm = []
        peak = 0
        for at in range(0,len(source),size):
            block = [x for v in source[at:at+size] for x in (v,v)]
            process.instructions.value = 0
            out = call(process,state,params,block)
            peak = max(peak,process.instructions.value)
            pcm.extend(out[::2])
        return pcm,peak

    assert render(50,0,100,8)[0] == source
    assert not any(render(50,0,0,16)[0])
    peaks = []
    for comp in (0,50,100):
        a,cost = render(comp,50,0,8)
        b,_ = render(comp,50,0,16)
        assert a==b
        peaks.append(max(abs(x) for x in a[-4096:]))
        if comp==50:
            assert max(a[:220])>2*peaks[-1]
            print("DMA8 peak instructions",cost)
    print("Sustained peak at Comp 0/50/100",peaks)
    assert peaks[0]>2*peaks[1] and peaks[1]>2*peaks[2]
