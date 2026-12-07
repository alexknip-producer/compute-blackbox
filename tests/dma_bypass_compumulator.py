#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise M12 admission through actual USB MIDI mappings and editor commands."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import struct
import subprocess
import wave
import math

from dma_admission_compumulator import MODULES, ROOT, RATE, command, status
from midi_compumulator import service_frame


def enable(frame, on):
    return dict(frame=frame, cc=21, value=127 if on else 0)


def expect(frame, **values):
    return dict(frame=frame, expect=values)


def editor(frame, op, index, payload=b""):
    body=struct.pack("<BIH",op,frame,index)+payload
    return dict(frame=frame,midi=service_frame(0x48,body).hex())


def simulate(args, name, spec, usb=False):
    path=args.output / (name+".json")
    path.write_text(json.dumps(spec))
    dest=path.with_suffix("")
    opts=["--usb-capture","--usb-playback"] if usb else []
    subprocess.run([ROOT/"tools/compumulator.sh","run","--mode","strict","--firmware",args.firmware,
                    "--input",args.output/"input.wav","--scenario",path,"--out",dest,*opts],check=True)
    report=json.loads((dest/"report.json").read_bytes())
    assert not report["late_blocks"] and not report["diagnostics"], name
    assert not any(report["after"][f"dma{i}.faults"]-report["before"][f"dma{i}.faults"]
                   for i in range(8))
    return report


def exercise(args,name,count,usb=False,fixed=False):
    full=(1<<count)-1
    bypass=full-2
    modules=[MODULES/"computressor.llfx",args.quad,MODULES/"glitschmaschine.llfx"][:count]
    spec=dict(dma=32 if fixed else "minimal",modules=list(map(str,modules)),
              scenes=[bypass,bypass,full,full],mappings=[[21,1,8],[22,1,0]],
              presets=[dict(index=1,scenes=[bypass]*4)],
              allow_dma_gap_frames=500,transitions=[])
    if name=="presets":
        spec["events"]=[dict(frame=2000,preset=1),expect(8000,llp_active=1),
                        dict(frame=13000,preset=0),expect(20000,llp_active=0)]
        spec["transitions"]=[dict(start=t,end=t+4000,allow=["masked","amp"]) for t in (2000,13000)]
        simulate(args,name,spec)
        return
    events=[enable(2000,True),expect(4500,**{"fx_live.enabled":full})]
    if fixed:
        # Use the real revision returned by ED_STATE to submit ED_LATENCY.
        state=simulate(args,name+"-revision",dict(spec,events=events+[editor(5000,35,0)]))
        reply,=state["usb"]["midi_received"]
        assert status(reply)==0
        bits=sum(b<<(7*i) for i,b in enumerate(reply[1:-1]))
        revision=(bits>>(8*14))&0xffffffff
        events.append(editor(5000,38,12,struct.pack("<IBB",revision,0,90)))
        spec["transitions"].append(dict(start=5000,end=8000,allow=["masked","amp"]))
    events += [enable(10000,False),expect(12500,**{"fx_live.enabled":bypass}),
               enable(15000,True),expect(17500,**{"fx_live.enabled":full}),
               dict(frame=20000,cc=22,value=127),dict(frame=23000,cc=22,value=0),
               dict(frame=26000,scene=1),expect(29000,**{"fx_live.enabled":bypass,"llp_edit.scene":1}),
               dict(frame=32000,scene=2),expect(35000,**{"fx_live.enabled":full,"llp_edit.scene":2})]
    if count==3:
        events.extend([enable(38000,False),command(42000,10,2),enable(48000,True),
                       expect(52000,**{"fx_live.enabled":3})])
    spec["events"]=events
    report=simulate(args,name,spec,usb)
    assert report["last_dma_frames"]==8 and not report["after"]["dma_admission.attempts"]
    if fixed or count==3:
        assert [status(msg) for msg in report["usb"]["midi_received"]]==[0]
    if usb:
        assert report["usb"]["packets"] and report["usb"]["out_packets"]


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("firmware",type=Path)
    parser.add_argument("output",type=Path)
    parser.add_argument("--quad",type=Path,default=MODULES/"quadramaschine.llfx")
    args=parser.parse_args()
    args.quad=args.quad.resolve()
    args.output=args.output.resolve()
    args.output.mkdir(parents=True,exist_ok=True)
    with wave.open(str(args.output/"input.wav"),"wb") as stream:
        stream.setparams((1,2,RATE,0,"NONE",""))
        period=[round(4500*math.sin(2*math.pi*i/240)) for i in range(240)]
        stream.writeframes(struct.pack("<240h",*period)*240)
    with ThreadPoolExecutor(4) as pool:
        jobs=[pool.submit(exercise,args,name,*cfg) for name,cfg in
              [("presets",(2,)),("two",(2,)),("three",(3,)),("usb",(2,True)),("fixed",(2,False,True))]]
        for job in jobs:
            job.result()


if __name__=="__main__":
    main()
