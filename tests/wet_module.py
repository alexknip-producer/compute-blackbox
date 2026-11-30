"""Exercise the installed pi32v2 entry with the declared worker block and pipeline."""
import ctypes as ct
from pathlib import Path
import tempfile
import sys
import struct

from latency_modules import call, module
from pi32_model import translate

blob = Path(sys.argv[1] if len(sys.argv)>1 else "build/host/fixtures/delay-wet.llfx").read_bytes()
frames, blocks = blob[60:62]
assert (blob[35], frames, blocks) == (1, 64, 2)
capacity = int.from_bytes(blob[26:28],"little") | int.from_bytes(blob[38:40],"little") << 16
with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    sync, Ref = module("build/host/fixtures/delay-sync.llfx", work/"sync")
    host=blob[33]==3
    payload=((68+24*blob[32]+int.from_bytes(blob[64:68],"little")+15)&~15) if blob[6]==4 else 64+16*blob[32]
    width=44 if host else 17
    process = translate(blob[payload:-4], int.from_bytes(blob[30:32],"little"),
                        work, capacity, width, frames).process
    state = (ct.c_uint8 * capacity)()
    cases=[(ms,0,120) for ms in (20,363,2000)]
    if host:
        cases += [(500,3,120),(250,4,120),(375,16,120),(200,10,100),(2000,3,30),(240,3,250)]
    for ms,division,bpm in cases:
        params = (ct.c_uint8 * width)(ms & 255, ms >> 8, 80, 0, 100, 0, 50)
        reference=(ct.c_uint8*16)(*params[:16])
        if host:
            params[4]=61
            params[8]=division
            params[17]=bpm
            if division:
                struct.pack_into("<ff",params,24,ms*48,1000/ms)
                params[0],params[1]=20,0
        ref = Ref()
        queue = [[0]*(2*frames) for _ in range(blocks)]
        first = None
        for t in range(0, 2*48*ms+frames, frames):
            src = [0]*(2*frames)
            if t == 0:
                src[:2] = [1048576, -655360]
            params[16] = int(t == 0)  # logical reset with old, nonzero ring memory
            wet = queue.pop(0)
            queue.append(call(process, state, params, src))
            expect = []
            for i in range(0,len(src),32):
                expect.extend(call(sync, ref, reference, src[i:i+32]))
            assert all(abs(w+d-y) <= 1 for w,d,y in zip(wet,src,expect)), (ms,t)
            if first is None and any(wet):
                first = t + next(i//2 for i,v in enumerate(wet) if v)
        assert first == ms*48+1
        print(f"PI32 {ms} ms (sync={division}, BPM={bpm}): dry sample 0, wet sample {first}, feedback matches synchronous reference")
