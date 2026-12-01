"""Render NEBELMASCHINE and count the instructions in the shipped PI32 entry."""
import ctypes as ct
import json
import math
import os
from pathlib import Path
import random
import struct
import subprocess
import tempfile
import zlib

from latency_modules import call
from pi32_model import translate

src = Path("modules/pedal-effects/nebelmaschine")
spec = json.loads((src / "module.json").read_text())
State = ct.c_uint8 * spec["state_bytes"]
Params = ct.c_uint8 * 44
package = Path("build/modules/pedal-effects/nebelmaschine.llfx")
parameters = spec["parameters"]


def knobs(**edits):
    div=edits.get("SYNC",0)
    bpm=edits.pop("bpm",120)
    bits = offset = 0
    for field in parameters:
        v = edits.pop(field["name"], field["default"])
        assert field["min"] <= v <= field["max"]
        bits |= v << offset
        offset += field.get("bits",field["max"].bit_length())
    assert not edits and offset == 128
    p = Params(*bits.to_bytes(16, "little"))
    p[17] = bpm
    if div:
        kind, exponent=divmod(div-1,6)
        hz=bpm/240 * (2**exponent) * (1,1.5,2/3)[kind]
        struct.pack_into("<ff",p,24,48000/hz,hz)
    return p


def compare(model, host):
    counter = ct.c_uint.in_dll(model, "instruction_count")
    for block in (8, 16):
        target, ref = State(), State()
        rng = random.Random(186)
        p = knobs()
        peaks = dict(cold=0, steady=0, edit=0)
        max_voices = 0
        for t in range(26000):
            edit = False
            if t in (1, 17500) or (t > 6000 and t % 61 == 0):
                p = knobs(**{f["name"]: rng.randint(f["min"],f["max"]) for f in parameters} |
                          {"GRAIN SIZE": 1000, "SYNC": 0, "DENSITY": 127, "SHAPE": t % 101,
                           "FREEZE": 0, "HOLD": 1, "FOOT MODE": t % 2})
                p[17] = 30+t%221
                p[19] = t%256
                edit = True
            if t%799 == 2:
                p[18] ^= 1
                p[19] = (p[19]+1)%256
                edit = True
            pcm = [rng.randrange(-8388608,8388608) for _ in range(2*block)]
            counter.value = 0
            y = call(model.process,target,p,pcm)
            reference = call(host.llfx_process,ref,p,pcm)
            assert max(abs(a-b) for a,b in zip(y,reference)) <= 1, (t,block,y,reference)
            assert min(y) >= -8388608 and max(y) <= 8388607
            kind = "cold" if t == 0 else "edit" if edit else "steady"
            peaks[kind] = max(peaks[kind],counter.value)
            max_voices = max(max_voices,host.voice_count(ref))
        assert max(peaks.values()) <= {8:12000,16:24000}[block], peaks
        assert max_voices == 16
        print(f"CPU0 PI32 instruction peaks per DMA{block} callback: {peaks}", flush=True)


def music(host):
    run = host.llfx_process
    # At unity output, dry stereo is bit-exact even at both PCM rails.
    p, state = knobs(DRY=57,WET=0), State()
    pcm = [-8388608,8388607,17,-31]*8
    assert call(run,state,p,pcm) == pcm

    assert call(run,State(),knobs(DRY=0,WET=0),pcm) == [0]*len(pcm)
    # From identical grain state, compare each isolated lane to their sum.
    p = knobs(DRY=0,WET=57,SYNC=3,POSITION=100)
    warm = State()
    for i in range(1600):
        call(run,warm,p,[((i+j)%53-26)*2400 for j in range(32)])
    def lane(dry,wet):
        state=State.from_buffer_copy(warm)
        values=knobs(DRY=dry,WET=wet,SYNC=3,POSITION=100)
        out=[]
        for i in range(128):
            y=call(run,state,values,[130000,-200000]*16)
            if i>=64: out.extend(y)
        return out
    dry,wet,both=lane(57,0),lane(0,57),lane(57,57)
    assert dry==[130000,-200000]*(len(dry)//2) and max(map(abs,wet))>100
    assert max(abs(d+w-t) for d,w,t in zip(dry,wet,both))<=1
    assert max(abs(w*10**.3-b) for w,b in zip(wet,lane(0,63)))<4

    def render(p, seconds, state, frequency=220, block=16):
        count = round(seconds*48000/block)*block
        out = []
        for t in range(0,count,block):
            signal = [round(400000*math.sin((t+k)*frequency*2*math.pi/48000))
                      for k in range(block)]
            out.extend(call(run,state,p,[y for x in signal for y in (x,x)]))
        return out

    # At matching 0 dB settings a sustained note has comparable stereo RMS
    # through the factory cloud and dry paths after the history has filled.
    levels = []
    for dry, wet in ((57, 0), (0, 57)):
        audio = render(knobs(DRY=dry, WET=wet), 6, State())[2*48000*2:]
        levels.append(math.sqrt(sum(x*x for x in audio)/len(audio)))
    delta_db = 20*math.log10(levels[1]/levels[0])
    assert abs(delta_db) < 1.5, delta_db

    # At a slow launch rate an abrupt bank retirement leaves a long gap.
    # Fork an audible mid-grain trajectory well away from the recording seam.
    for block in (8,16):
        for mode in (0,1):
            p = knobs(DRY=0,WET=57, SYNC=3, POSITION=175, WIDTH=0, SPREAD=0,
                      **{"GRAIN SIZE":450, "MOTION DEP":0,"HOLD":1,"FOOT MODE":mode})
            s = State()
            render(p,1.2,s,block=block)
            untouched = State.from_buffer_copy(s)
            q = Params.from_buffer_copy(p)
            pcm = [1500000]*(2*block)
            peak = 0
            for step in range(384):
                if step in (0,12,16,32):
                    p[18] ^= 1
                    if p[18]:
                        p[19] += 1
                old_head = host.write_head(s)
                y = call(run,s,p,pcm)
                frozen = bool(p[19] & 1) if mode else bool(p[18])
                assert (host.write_head(s)-old_head)%32768 == (0 if frozen else block//2)
                assert y == call(run,untouched,q,pcm), (block,mode,step)
                peak = max(peak,max(map(abs,y)))
            assert peak > 10000

    # Resume with an opposite-polarity input. The stored seam itself must
    # stay continuous for a future grain crossing it in either direction.
    p = knobs(FEEDBACK=0, **{"HOLD":1,"FOOT MODE":1})
    s = State()
    for _ in range(100):
        call(run,s,p,[4194304]*32)
    head = host.write_head(s)
    last = host.recorded(s,(head-1)%32768)
    assert abs(last - 16384) <= 1, last  # unity DC gain into 16-bit history
    p[19] = 255  # an odd number of presses, independent of held state
    for _ in range(100):
        call(run,s,p,[-4194304]*32)
    assert host.write_head(s)==head
    p[19] = 0
    for _ in range(17):
        call(run,s,p,[-4194304]*32)
    splice = [host.recorded(s,(head+i)%32768) for i in range(129)]
    assert splice[0]==last and last>1000 and abs(splice[-1]+last)<=1, (head,last,splice[0],splice[-1])
    assert max(abs(a-b) for a,b in zip(splice,splice[1:])) <= 2*last/128+2

    for semitones in (-24,-12,0,7,12,24):
        p = knobs(PITCH=24+semitones, DRY=0,WET=57, SPREAD=0, WIDTH=0, REVERSE=0,
                  FEEDBACK=0, **{"MOTION DEP":0, "GRAIN SIZE":100, "SPRAY":0, "SYNC":5})
        audio = render(p,1.5,State())[48000::2]
        target = 220*2**(semitones/12)
        # The median crossing period excludes the longer gaps between grains.
        crossings = [i for i in range(1,len(audio)) if audio[i-1] <= 0 < audio[i]]
        periods = sorted(b-a for a,b in zip(crossings,crossings[1:]))
        actual = 48000/periods[len(periods)//2]
        assert abs(actual/target-1) < .025, (semitones,actual)

    p = knobs(DRY=0,WET=57, WIDTH=31, FEEDBACK=0, SYNC=16)
    for block in (8,16):
        s = State()
        audio = render(p,1.5,s,block=block)
        if block == 8:
            reference = audio
        else:
            assert audio == reference, "DMA slice changes the sound"
        assert max(abs(a-b) for a,b in zip(audio[::2],audio[1::2])) > 20000
    # The frozen texture survives longer than the entire history with zero input.
    for mode in (0,1):
        p = knobs(DRY=0,WET=57, DENSITY=95, FEEDBACK=0, **{"FOOT MODE":mode,"HOLD":1})
        state = State()
        render(p,1.5,state)
        which = 0
        p[19+which] = 1
        p[18] = 1<<which
        start = host.write_head(state)
        if mode:
            call(run,state,p,[0]*32)
            p[18] = 0
        frozen = render(p,1.8,state,frequency=0)
        assert start == host.write_head(state) and max(map(abs,frozen[-4800:])) > 10000
        if mode:
            p[19+which] += 1
        p[18] = 0
        tail = render(p,2.6,state,frequency=0)
        assert host.write_head(state) != start and max(map(abs,tail[-4800:])) <= 1
    # Source velocities at successive launches verify pitch choices even when
    # overlapping notes would be inseparable in a zero-crossing measurement.
    for scale,degrees in enumerate(([0],[0,7],[0,2,4,5,7,9,11],[0,2,3,5,7,8,10],[0,3,5,7,10]),1):
        p = knobs(SCALE=scale, SPREAD=100, REVERSE=100, DENSITY=100,
                  **{"MOTION DEP":0, "GRAIN SIZE":10})
        s, heard = State(), set()
        for _ in range(3000):
            call(run,s,p,[0]*32)
            rate = host.voice_rate(s,0)
            if rate:
                assert rate < 0
                semi = 12*math.log2(-rate)
                assert abs(semi-round(semi)) < .001 and abs(round(semi)) <= 24
                heard.add(round(semi)%12)
        assert heard == set(degrees), (scale,heard)

    for glide in (-12,12):
        p = knobs(GLIDE=glide+12, SPREAD=0, SYNC=1, **{"MOTION DEP":0, "GRAIN SIZE":100})
        s = State()
        for _ in range(299):
            call(run,s,p,[0]*32)
        # One 2400-sample grain, eight ticks short of its requested endpoint.
        assert abs(12*math.log2(host.voice_rate(s,0))-glide) < .09

    # A warmed instance must also settle to bit-exact unity dry.
    p = knobs(DRY=57,WET=0)
    for _ in range(65):
        result = call(run,s,p,pcm)
    assert result == pcm
    for div in range(1,19):
        for bpm in (30,73,250):
            p = knobs(SYNC=div,bpm=bpm)
            s = State()
            call(run,s,p,[0]*16)
            kind,group = divmod(div-1,6)
            frequency = bpm/240*(2**group)*(1,1.5,2/3)[kind]
            assert abs(host.grain_hz(s)-frequency) < .00001
    for density in range(101):
        state=State()
        call(run,state,knobs(DENSITY=density),[0]*16)
        assert abs(host.grain_hz(state)-.5*160**(density/100)) < .001

    # Exercise a coherent, unpitched cloud with 16 voices and maximum feedback.
    # The return must stay bounded during sustain and decay once input stops.
    state=State()
    p=knobs(DRY=0,WET=57,DENSITY=127,FEEDBACK=100,WIDTH=0,SPREAD=0,SHAPE=100,
            POSITION=110,SPRAY=0,RHYTHM=31,**{"GRAIN SIZE":250,"MOTION DEP":0})
    assert not any(call(run,state,p,[0]*16))
    assert abs(host.grain_hz(state)-192)<.001 and abs(host.feedback_gain(state)-.994)<.00001
    sustain=render(p,3,state,frequency=160,block=8)
    assert host.voice_count(state)==16 and max(map(abs,sustain))<8388607
    tail=[call(run,state,p,[0]*16) for _ in range(18000)]
    mean_power=lambda blocks: sum(x*x for block in blocks for x in block)/(16*len(blocks))
    initial=mean_power(tail[1000:2000])
    assert initial>10000 and mean_power(tail[-3000:]) < .93*initial, (initial,mean_power(tail[-3000:]))
    print("PASS 192 grains/s, 16 voices, bounded 0.994 feedback and decay after silence")
    print("PASS stereo dry, pitched audio, stereo cloud, freeze/release, all 18 tempo divisions")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        (work/"probe.c").write_text('#include "gx_engine.h"\n'
            'unsigned voice_count(Nebel *e) {return e->voices;}\n'
            'int recorded(Nebel *e,unsigned i) {return e->history[i];}\n'
            'unsigned write_head(Nebel *e) {return e->write;}\n'
            'float feedback_gain(Nebel *e) {return e->feedback;}\n'
            'float grain_hz(Nebel *e) {return e->density*GX_RATE;}\n'
            'float voice_rate(Nebel *e,unsigned i) {return e->grains[i].remaining ? e->grains[i].rate/65536.f : 0.f;}\n')
        subprocess.run([os.environ.get("CC","cc"),"-std=c11","-O2","-ffp-contract=off",
                        "-fPIC","-shared","-Isdk/llfx","-I"+str(src),"-DLLFX_SAMPLE_RATE=48000",
                        src/"gx_engine.c", work/"probe.c","-o",work/"host.so"],check=True)
        host = ct.CDLL(str(work/"host.so"))
        host.grain_hz.restype = ct.c_float
        host.feedback_gain.restype = ct.c_float
        host.voice_rate.restype = ct.c_float
        b = package.read_bytes()
        assert b[6] == 4 and b[32:36] == bytes((23,3,1,0))
        assert int.from_bytes(b[-4:],"little") == zlib.crc32(b[:-4])
        assert b[40:58] == b"NEBELMASCHINE\0SFX\0"
        text = (68+24*b[32]+int.from_bytes(b[64:68],"little")+15)&~15
        model = translate(b[text:text+int.from_bytes(b[28:30],"little")],int.from_bytes(b[30:32],"little"),work,
                          ct.sizeof(State),44,16,count_instructions=True)
        compare(model,host)
        music(host)
