"""Exercise the installed pi32v2 entry with the declared worker block and pipeline."""
import ctypes as ct
from pathlib import Path
import tempfile

from latency_modules import call, module
from pi32_model import translate

blob = Path("build/modules/DIGITAL-DELAY-WET.llfx").read_bytes()
frames, blocks = blob[60:62]
assert (blob[35], frames, blocks) == (1, 64, 2)
capacity = int.from_bytes(blob[26:28],"little") | int.from_bytes(blob[38:40],"little") << 16
with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    sync, Ref = module("web/modules/m6-chain-01/DIGITAL-DELAY.llfx", work/"sync")
    process = translate(blob[64+16*blob[32]:-4], int.from_bytes(blob[30:32],"little"),
                        work, capacity, 17, frames).process
    state = (ct.c_uint8 * capacity)()
    for ms in (20, 363, 2000):
        params = (ct.c_uint8 * 17)(ms & 255, ms >> 8, 80, 0, 100, 0, 50)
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
                expect.extend(call(sync, ref, params, src[i:i+32]))
            assert all(abs(w+d-y) <= 1 for w,d,y in zip(wet,src,expect)), (ms,t)
            if first is None and any(wet):
                first = t + next(i//2 for i,v in enumerate(wet) if v)
        assert first == ms*48+1
        print(f"PI32 {ms} ms: dry sample 0, wet sample {first}, feedback matches synchronous reference")
