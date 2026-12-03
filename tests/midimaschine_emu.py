"""Measure the packaged tracker and check foot gestures on the strict board model."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import math
from pathlib import Path
import struct
import subprocess
import wave

ROOT = Path(__file__).resolve().parents[1]
MODULE = ROOT / "web/modules/pedal-effects-v1/midimaschine.llfx"
DRIVE = MODULE.with_name("KENTAUR.llfx")


def run(firmware, folder, name, modules, signal, dma, config, *, capture=False):
    config["require_execution"] = [p.name for p in modules]
    scenario = folder / (name + ".json")
    scenario.write_text(json.dumps(config))
    out = folder / name
    args = [ROOT / "tools/compumulator.sh", "run", "--mode", "strict", "--mhz", "360",
            "--firmware", firmware, "--input", signal, "--dma", str(dma),
            "--scenario", scenario, "--out", out]
    if capture: args.append("--usb-capture")
    for path in modules:
        args += ["--module", path]
    subprocess.run(args, cwd=ROOT, check=True)
    report = json.loads((out / "report.json").read_text())
    assert report["last_dma_frames"] == dma and not report["late_blocks"] and not report["dma_gap_frames"]
    return report


def check_tuner(firmware, folder):
    signal=folder / "tuner-hold.wav"
    with wave.open(str(signal), "wb") as wav:
        wav.setparams((2, 2, 48000, 0, "NONE", ""))
        phase, data=0., bytearray()
        for i in range(110000):
            phase+=(224 if i<69000 else 329.63)*2*math.pi/48000
            sample=int(13000*math.sin(phase)) if i>=1000 else 0
            data.extend(struct.pack("<hh",sample,sample))
        wav.writeframes(data)

    events=[
        dict(frame=200, midi="f07d0102f7"),
        dict(frame=6500, button="up", action="hold", duration=17000),
        dict(frame=30000, button="up", action="hold", duration=35500),
        dict(frame=30000, button="down", action="hold", duration=35500),
        dict(frame=87000, expect={"tuning":1,"tuner.note":64}),
        dict(frame=90000, button="up", action="hold", duration=2500),
        dict(frame=96500, expect={"tuning":0}),
    ]
    report=run(firmware, folder, "tuner-mute", [MODULE,MODULE.with_name("schwarzloch.llfx")],
               signal, 8, {"parameters":{"0":{"HOLD LATCH":1,"PITCH BEND":2}}, "events":events}, capture=True)
    usb=report["usb"]
    trace=list(zip(usb["midi_frames"],usb["midi_received"]))
    notes=[(at,msg[:2]) for at,msg in trace if msg[0] in (0x80,0x90)]
    assert [msg for _,msg in notes]==[[0x90,57],[0x80,57],[0x90,64]],trace
    assert 63000<notes[1][0]<67500 and notes[2][0]>92500,trace
    assert any(msg==[0xe0,0,64] for at,msg in trace if notes[1][0]<=at<67500),trace
    with wave.open(str(folder / "tuner-mute/output.wav"),"rb") as wav:
        wav.setpos(67000)
        assert not any(wav.readframes(23000))
        wav.setpos(96000)
        assert any(wav.readframes(1000))
    with wave.open(str(folder / "tuner-mute/usb.wav"),"rb") as wav:
        wav.setpos(75000)
        samples=struct.unpack("<2000h",wav.readframes(1000))
        assert max(samples)>5000 and min(samples)<-5000, "USB capture muted in tuner"
    print("PASS DMA8 tuner: latched note released, bend centered, wet output silent, tracking resumed",trace)


def main(args):
    folder = args.out.resolve()
    folder.mkdir(parents=True, exist_ok=False)
    clip = folder / "guitar.wav"
    subprocess.run(["ffmpeg", "-v", "error", "-ss", "0.94", "-t", "0.4", "-i",
                    args.audio / "1a-Low-E.wav", "-ar", "48000", "-ac", "2",
                    "-c:a", "pcm_s16le", clip], check=True)

    def bench(case):
        rate, dma, module = case
        report = run(args.firmware, folder, f"di-{rate}-{dma}", [DRIVE, module], clip, dma,
                     {"scenes": [3, 1, 1, 1], "events": [{"frame": 15000, "scene": 1}]})
        usb = report["usb"]
        assert [msg[:2] for msg in usb["midi_received"]] == [[144, 40], [128, 40]]
        published = next(t for t, pending in usb["voice_pending_changes"] if pending)
        return dict(rate=rate, dma=dma, peak_us=report["irq_peak_us"],
                    mean_irq_percent=report["cpu0_irq_percent"], slack_us=report["minimum_slack_us"],
                    usb_ms=(usb["midi_frames"][0]-published)/48)

    cases = [(12000, dma, MODULE) for dma in (8, 16, 32, 64, 128)]
    if args.alternate:
        cases.append((16000, 8, args.alternate.resolve()))
    with ThreadPoolExecutor(max_workers=2) as pool:
        results = list(pool.map(bench, cases))
    print(json.dumps(results, indent=2))

    bass = folder / "bass.wav"
    with wave.open(str(bass), "wb") as wav:
        wav.setparams((2, 2, 48000, 0, "NONE", ""))
        data = bytearray()
        for i in range(24000):
            phase = i * 2 * math.pi * 30.8677 / 48000
            sample = int(12000*(.7*math.sin(phase)+.23*math.sin(2*phase)+.07*math.sin(3*phase)))
            sample = sample if 960 <= i < 18000 else 0
            data.extend(struct.pack("<hh", sample, sample))
        wav.writeframes(data)
    r = run(args.firmware, folder, "bass-dma8", [DRIVE, MODULE], bass, 8,
            {"parameters": {"1": {"INSTRUMENT": 1}}})
    usb = r["usb"]
    assert [m[:2] for m in usb["midi_received"]] == [[144, 23], [128, 23]]
    print("B0 IRQ peak, us", r["irq_peak_us"], "USB frames", usb["midi_frames"],
          "router changes", usb["voice_pending_changes"])

    # The input changes from A3 to E4 while the pedal holds A3.
    gesture = folder / "gesture.wav"
    with wave.open(str(gesture), "wb") as wav:
        wav.setparams((2, 2, 48000, 0, "NONE", ""))
        phase, data = 0., bytearray()
        for i in range(60000):
            phase += (220 if i<26000 else 329.63)*2*math.pi/48000
            sample = int(13000*math.sin(phase)) if 1000<i<53000 else 0
            data.extend(struct.pack("<hh", sample, sample))
        wav.writeframes(data)
    for latch in (0, 1):
        events = [dict(frame=6500, button="up", action="hold", duration=17000 if latch else 32000)]
        if latch:
            events.append(dict(frame=33000, button="up", action="hold", duration=16000))
        events.append(dict(frame=34000, midi="f07d4c4401015408256a04f7"))
        r = run(args.firmware, folder, f"hold-{latch}", [MODULE], gesture, 8,
                {"parameters": {"0": {"HOLD LATCH": latch}}, "events": events})
        trace = list(zip(r["usb"]["midi_frames"], r["usb"]["midi_received"]))
        notes = [(t, m[:2]) for t, m in trace if m[0] != 240]
        assert [m for _, m in notes] == [[144, 57], [128, 57], [144, 64], [128, 64]]
        assert notes[1][0] == notes[2][0]
        status = next(m for _, m in trace if m[0] == 240)
        assert status[12] == 64 and status[18] == 1 and status[21] == 57
        print("PASS HOLD", "latch" if latch else "momentary", trace)
    check_tuner(args.firmware, folder)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("firmware", type=Path, help="FWSC beside its matching compute.elf")
    parser.add_argument("audio", type=Path, help="Cycfi Q test/audio_files")
    parser.add_argument("out", type=Path, help="new output directory")
    parser.add_argument("--alternate", type=Path, help="same LLFX compiled with -D TRACK_DIV=3")
    main(parser.parse_args())
