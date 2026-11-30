"""POLYHARM acoustic, tracker and packaged PI32 regressions at 48 kHz."""
import ctypes as ct
import math
from pathlib import Path
import random
import struct
import subprocess
import sys
import tempfile
import wave

from latency_modules import call, module

RATE = 48000
SOURCE = Path("modules/pedal-effects/polyharm/polyharm.c").resolve()
PACKAGE = Path("build/modules/pedal-effects/polyharm.llfx")
Params = ct.c_uint8 * 16
STEPS = [-7,-4,-3,-2,-2,2,2,3,4,7,8,8,9,9,10,10,11,12,12,13,13,14]
FIXED = [-12,-7,-5,-4,-3,3,4,5,7,12,*range(13,25)]
SCALES = ["024579B", "023578A", "023578B", "023579A", "013578A", "024679B", "024579A", "013568A"]


def hz(note):
    return 440 * 2**((note-69)/12)


def pluck(note, frames, bass=False):
    out = []
    phase = 0
    for i in range(frames):
        t = i / RATE
        pitch = note(t) if callable(note) else note
        phase += 2 * math.pi * hz(pitch) / RATE
        a, b = (.042, .15) if bass else (.13, .05)
        wavelet = a*math.sin(phase) + b*math.sin(2*phase) + .017*math.sin(3*phase)
        out.append(round((2**23) * min(1, t/.002) * math.exp(-1.5*t) * wavelet))
    return out


def amplitude(samples, note):
    samples = samples[len(samples)//2:]
    real = imag = 0
    for i, x in enumerate(samples):
        v = x*(1-math.cos(2*math.pi*i/len(samples)))
        theta = i*2*math.pi*hz(note)/RATE
        real += v*math.cos(theta)
        imag += v*math.sin(theta)
    return 2*math.hypot(real, imag)/(len(samples)*2**23)


def host(work):
    src = work/"inspect.c"
    src.write_text(f'#include "{SOURCE}"\n' + """
unsigned note(Harmony *s) { return s->note; }
unsigned recent(Harmony *s) { return s->yin.filled; }
float wet_tap(Harmony *s,unsigned fade) {
    // A single impulse is under the delayed read head only. Halfway between
    // the two addresses its contribution must be half as large.
    s->history.ring[4096-384-3-599]=1.f;
    s->ahead_fade=fade;
    return tracked_voice(s,0,0);
}
unsigned fade(Harmony *s) { return s->ahead_fade; }
unsigned ramp(Harmony *s, unsigned i) { return s->glide[i].remaining; }
unsigned tap(Harmony *s,unsigned head) {
    float phase=wrap1(s->voice[0].phase+.5f*head);
    return 3.f+phase*TRACK_WIDTH+s->voice[0].offset[head];
}
float weight(Harmony *s) { float g=lfo_sin(s->voice[0].phase*.5f); return g*g; }
int fixed(unsigned i) { return fixed_semitones(i); }
int shift(unsigned mode,unsigned key,unsigned midi,unsigned interval) {
    Harmony s={0};
    uint8_t p[16]={0};
    p[0]=interval; p[2]=mode; p[3]=key;
    s.note=midi;
    set_scale(s.scale,mode);
    s.steps[0]=scale_steps(interval);
    tune(&s,p,1,1);
    return s.last_shift[0];
}""")
    lib = work/"host.so"
    subprocess.run(["cc","-std=c11","-O2","-ffp-contract=off","-shared","-fPIC",
                    "-DLLFX_SAMPLE_RATE=48000","-Isdk/llfx",str(src),"-o",str(lib)],check=True)
    model=ct.CDLL(str(lib))
    model.wet_tap.restype=ct.c_float
    model.weight.restype=ct.c_float
    return model


def render(process, state, params, signal, size=8, after=None):
    pcm = []
    for at in range(0,len(signal),size):
        stereo = [x for v in signal[at:at+size] for x in (v,v)]
        out = call(process,state,params,stereo)
        assert out[::2] == out[1::2]
        pcm.extend(out[::2])
        if after:
            after(at+len(stereo)//2)
    return pcm


def scale_checks(lib):
    for idx, shift in enumerate(FIXED):
        assert lib.fixed(idx)==shift
    for mode, pcs in enumerate(SCALES, 1):
        scale=[int(pc,16) for pc in pcs]+[12]
        for key in range(12):
            for midi in range(48,60):
                pc=(midi-key)%12
                degree=min(range(8),key=lambda d:abs(scale[d]-pc))
                for interval, distance in enumerate(STEPS):
                    octaves, idx=divmod(degree+distance,7)
                    assert lib.shift(mode,key,midi,interval)==scale[idx]+12*octaves-pc


def acoustics(lib, State):
    immediate=lib.wet_tap(State(),0)
    delayed=lib.wet_tap(State(),64)
    assert immediate==0 and delayed>.1 and abs(lib.wet_tap(State(),32)-.5*delayed)<1.e-6
    state=State()
    p=Params(6,85,1,0,9,0,0,0,100,85)
    data=pluck(48,16384)
    pcm=render(lib.llfx_process,state,p,data)
    for note, threshold in [(48,.08),(52,.032),(55,.032)]:
        assert amplitude(pcm,note)>threshold, (note,amplitude(pcm,note))
    p[2]=2
    out=render(lib.llfx_process,state,p,data)
    assert amplitude(out,51)>.032 and amplitude(out,52)<.012
    p[4]=0
    out=render(lib.llfx_process,state,p,data)
    assert amplitude(out,51)>.06 and amplitude(out,55)<.012
    p[5],p[6]=244,1  # 500 ms
    p[3]=2
    render(lib.llfx_process,state,p,data[:8])
    assert 23980<lib.ramp(state,0)<24000
    remaining=lib.ramp(state,0)
    p[4]=22
    render(lib.llfx_process,state,p,data[:8])
    assert lib.ramp(state,0)==remaining-8 and not lib.ramp(state,1)
    p[2]=0
    p[0],p[4],p[8]=9,0,0
    chord=[sum(tones)//3 for tones in zip(*(pluck(n,24576) for n in (48,52,55)))]
    state=State()
    out=render(lib.llfx_process,state,p,chord)
    for n in (60,64,67):
        assert amplitude(out,n)>.002+8*amplitude(out,n-12), (n,amplitude(out,n))
    assert not lib.recent(state)
    for mode in (0,1,2,3):
        state=State()
        p[2],p[7],p[8]=int(bool(mode)),max(0,mode-1),100
        impulse=[1234567]+[0]*15
        assert render(lib.llfx_process,state,p,impulse) == impulse
    state=State()
    p=Params(6,85,1,0,9,0,0,1,0,85)
    bass=pluck(28,12288,True)
    render(lib.llfx_process,state,p,bass[:8192])
    assert lib.note(state)==28 and lib.fade(state)==0
    p[7]=2
    for i in range(8):
        render(lib.llfx_process,state,p,bass[8192+i*8:8200+i*8])
        assert lib.note(state)==28 and lib.fade(state)==8*(i+1)
    p[7]=1
    render(lib.llfx_process,state,p,bass[8256:8320])
    assert lib.note(state)==28 and lib.fade(state)==0
    print("48 kHz: all keys, scales and intervals, two audible voices, live key/scale edits, glide, fixed chord and zero-frame dry")


def tracking(lib, State):
    # Truth comes from the fundamental driving the synthetic string. The low B
    # and E have a second harmonic over three times stronger than the fundamental.
    for bass, notes in [(False,[40,52,64,76,88]),(True,[23,28,33,43])]:
        locks={}
        for note in (range(23,56) if bass else range(40,89)):
            p=Params(6,85,1,0,9,0,0,bass,100,85)
            state=State()
            observed=[]
            render(lib.llfx_process,state,p,pluck(note,9600,bass),after=lambda _:observed.append(lib.note(state)))
            active=[v for v in observed if v]
            assert active and set(active)=={note}, (note,set(active))
            locks[note]=(observed.index(note)+1)*8/48
            render(lib.llfx_process,state,p,[0]*6144)
            assert lib.note(state)==0
        print("BASS" if bass else "FAST", "first lock ms", [round(min(locks.values()),1),round(max(locks.values()),1)],
              "selected notes", {n:round(locks[n],1) for n in notes})
        # Include rapid actual octave changes in the one-hop lookahead comparison.
        phrase=[notes[i%len(notes)] for i in [0,1,0,2,1,2,3,0]]
        state=State()
        trace=[]
        truth=[]
        taps=[]
        def collect(_):
            trace.append(lib.note(state))
            taps.append((lib.tap(state,0),lib.tap(state,1),lib.weight(state)))
        for n in phrase:
            render(lib.llfx_process,state,p,pluck(n,3840,bass),after=collect)
            truth.extend([n]*480)
        assert all(trace[(i+1)*480-1]==n for i,n in enumerate(phrase))
        # YIN sees the live input while the wet taps already read older audio.
        # Score the detected note against the source time of each interpolated
        # grain, weighted by its actual crossfade. Move only the wet reads by
        # another 384 samples for the candidate, keeping identical YIN decisions.
        scores=[]
        for extra in (0,384):
            total=correct=0
            for i,(da,db,g) in enumerate(taps):
                for delay,weight in ((da,g),(db,1-g)):
                    source=(i*8+7-delay-extra)//8
                    if source>=0:
                        correct+=weight*(trace[i]==truth[source])
                        total+=weight
            scores.append(round(100*correct/total,1))
        print("BASS" if bass else "FAST","rapid phrase wet-source accuracy at 0/+8 ms (%)",scores)
    for start,finish in [(23,26),(28,31)]:
        state=State()
        trace=[]
        def slide(t):
            return start+(finish-start)*min(1,max(0,(t-.16)/.16))+.32*math.sin(38*t)
        render(lib.llfx_process,state,p,pluck(slide,24000,True),after=lambda _:trace.append(lib.note(state)))
        changes=[n for i,n in enumerate(trace) if n and (not i or n!=trace[i-1])]
        assert changes==list(range(start,finish+1)), changes


def packaged(lib, State, work):
    native, NativeState=module(PACKAGE,work/"pi32",True)
    p=Params(21,85,0,0,22,0,0,0,100,85)
    rng=random.Random(313)
    noise=[rng.randrange(-300000,300001) for _ in range(2048)]
    for mode in (0,1,2,3):
        p[2],p[7]=int(bool(mode)),max(0,mode-1)
        signal=pluck(28 if mode>=2 else 52,8192,mode>=2)+noise+pluck(43,4096)
        outputs=[]
        peaks=[]
        host_out=render(lib.llfx_process,State(),p,signal)
        for size in (8,16):
            costs=[]
            def count(_):
                costs.append(native.instructions.value)
                native.instructions.value=0
            native.instructions.value=0
            outputs.append(render(native,NativeState(),p,signal,size,count))
            peaks.append(max(costs))
        assert outputs[0]==outputs[1],mode
        error=max(abs(x-y) for x,y in zip(outputs[0],host_out))
        assert error<=3,(mode,error)
        print(("FIXED","FAST","BASS","BASS +8 ms")[mode],"two-voice PI32 peak instructions DMA8/16",*peaks)


    # Edits land on the same input sample in both schedules, including
    # crossfading the bass wet taps while both voices have a confirmed note.
    controls=Params(6,85,2,0,9,0,0,1,100,85)
    notes=pluck(28,8192,True)+pluck(31,8192,True)+pluck(64,8192)
    def changes(process,state,size,count=False):
        out=[]
        peak=0
        for at in range(0,len(notes),size):
            controls[2]=2 if at<18432 else 0
            controls[3]=(at//512)%12
            controls[4]=22 if (at//2048)%2 else 9
            controls[5],controls[6]=244,1
            controls[7]=1+((at//256)%2) if at<16384 else 0
            block=notes[at:at+size]
            if count: process.instructions.value=0
            out+=call(process,state,controls,[x for v in block for x in (v,v)])[::2]
            if count: peak=max(peak,process.instructions.value)
        return out,peak
    reference,_=changes(lib.llfx_process,State(),8)
    eight,a=changes(native,NativeState(),8,True)
    sixteen,b=changes(native,NativeState(),16,True)
    assert eight==sixteen and max(abs(x-y) for x,y in zip(eight,reference))<=3
    print("Live control transitions PI32 peak instructions DMA8/16",a,b)


def recordings(lib,State,folder):
    # Optional original Pitschmaschine DI recordings. Check streaming, levels
    # and voiced occupancy without assigning a single ground-truth note to chords.
    for name in ("lead","arpeggio","chords"):
        with wave.open(str(folder/(name+".wav")),"rb") as f:
            assert f.getnchannels()==1 and f.getsampwidth()==2
            rate=f.getframerate()
            data=struct.unpack("<%dh"%f.getnframes(),f.readframes(f.getnframes()))
        samples=[]
        for i in range(min(len(data)*RATE//rate-2,RATE*6)):
            at,frac=divmod(i*rate,RATE)
            samples.append(round(256*(data[at]+(data[at+1]-data[at])*frac/RATE)))
        state=State()
        p=Params(6,75,1,0,9,0,0,0,100,75)
        notes=[]
        a=render(lib.llfx_process,state,p,samples,8,lambda _:notes.append(lib.note(state)))
        b=render(lib.llfx_process,State(),p,samples,16)
        assert a==b and any(notes)
        print("Donor DI",name,"voiced blocks",sum(bool(x) for x in notes),"/",len(notes))


if __name__=="__main__":
    with tempfile.TemporaryDirectory() as tmp:
        work=Path(tmp)
        lib=host(work)
        State=ct.c_uint8*int.from_bytes(PACKAGE.read_bytes()[26:28],"little")
        scale_checks(lib)
        acoustics(lib,State)
        tracking(lib,State)
        packaged(lib,State,work)
        if len(sys.argv)>1:
            recordings(lib,State,Path(sys.argv[1]))
