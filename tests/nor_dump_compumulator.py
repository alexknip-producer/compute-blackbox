"""Probe the USB dump session and audio resume in the packaged PI32 firmware."""
from pathlib import Path
import argparse
import struct
import subprocess
import json

from midi_compumulator import service_frame

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("firmware", type=Path)
parser.add_argument("output", type=Path)
args = parser.parse_args()
out = args.output.resolve()
out.mkdir(parents=True)
pages = (65535, 0, 0, 2, 1, 65534)
events = [dict(frame=2000 + 400*i,
               midi=service_frame(0x48, struct.pack("<BIH",61,123,page)).hex())
          for i,page in enumerate(pages)]
spec = out/"probe.json"
spec.write_text(json.dumps(dict(dma=16,events=events)))
run = out/"capture"
subprocess.run(["tools/compumulator.sh","run","--firmware",args.firmware,
                "--mode","strict","--scenario",spec,"--out",run])
r=json.loads((run/"report.json").read_bytes())
assert not r["failure"] and r["last_dma_frames"]==16
replies=[]
for m in r["usb"]["midi_received"]:
    bits=sum(v<<(7*i) for i,v in enumerate(m[1:-1]))
    raw=bits.to_bytes(160,"little")
    replies.append(raw[6:6+raw[3]])
assert len(replies)==len(pages),len(replies)
for reply,page,status in zip(replies,pages,[0,0,0,5,0,0]):
    assert reply[:8]==struct.pack("<BIHB",61,123,page,status), reply[:8]
assert int.from_bytes(replies[0][12:16],"little")==0x100000
assert len(replies[1])==136 and replies[1]==replies[2]
pkg=args.firmware.read_bytes()
logical=b"".join(pkg[i:i+47] for i in range(0,960,48))+pkg[960:]
assert replies[1][8:]==logical[0x400:0x480] and replies[4][8:]==logical[0x480:0x500]
assert r["late_blocks"]==r["overwritten_blocks"]==r["masked_blocks"]==0
last_block=json.loads((run/"blocks.jsonl").read_text().splitlines()[-1])
assert last_block["amp"] and last_block["end"]>=r["frames"] and last_block["frames"]==16
assert [d["reason"] for d in r["diagnostics"]]==["DMA stopped during audio","unexpected hardware MUTE"]
print("PASS physical header pages, retry, out-of-order rejection and DMA16 resume")
