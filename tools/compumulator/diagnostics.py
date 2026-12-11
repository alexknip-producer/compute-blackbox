"""Scan DMA traces with bounded memory, including captures with long tails."""

import json
from itertools import chain


def blocks(path):
    with path.open() as f:
        for line in f:
            yield json.loads(line)


def timing_failures(path, report, script):
    first = {}
    previous_end = 0
    masked = 0
    peak_dma = 0
    changes = {}
    transitions = script.get("transitions", [])
    for b in blocks(path):
        peak_dma = max(peak_dma, b["frames"])
        start = b["end"] - b["frames"]
        for key, value in b["counter_changes"].items():
            if value > report["before"].get(key, 0):
                changes.setdefault(key, start)
        if b["late"]:
            first.setdefault("late DMA block", start)
        if b["overwritten"]:
            first.setdefault("overwritten pending DMA block", start)
        if start > previous_end and report["dma_gap_frames"] > script.get("allow_dma_gap_frames", 0):
            first.setdefault("DMA stopped during audio", previous_end)
        for field, problem, label in [
            ("masked", b["masked"] > masked, "masked DMA completions"),
            ("amp", not b["amp"], "unexpected hardware MUTE"),
        ]:
            if problem and not any(
                w["start"] <= start < w["end"] and field in w["allow"] for w in transitions
            ):
                first.setdefault(label, start)
        previous_end, masked = b["end"], b["masked"]
    report["peak_dma_frames"] = peak_dma
    for key, start in changes.items():
        # Include transient counters the guest cleared later in the run.
        if (
            key in ("wet.misses", "spl.misses", "fm1_cpu1_fault.count", "fm1_cpu1_mb.rejected")
            or (key.startswith("usb_audio.") and key.endswith((".overruns", ".underruns")))
            or key.endswith(".faults")
        ):
            first.setdefault(f"{key} increased", start)
    return [(frame, reason) for reason, frame in first.items()]


def contexts(path, frames):
    frames = sorted(set(frames))
    result = {frame: [] for frame in frames}
    if not frames:
        return result
    it = blocks(path)
    prev, current = None, next(it, None)
    i = 0
    for following in chain(it, [None]):
        if current is None:
            break
        while i < len(frames) and (frames[i] < current["end"] or following is None):
            result[frames[i]] = [b for b in (prev, current, following) if b is not None]
            i += 1
        if i == len(frames):
            break
        prev, current = current, following
    return result
