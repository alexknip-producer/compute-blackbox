"""Compare simultaneous decoded DAT1 and DAT0 stereo frames at settled unity."""
import argparse
import csv
import itertools
import sys
from collections import deque


def frames(rows):
    previous = None
    for row in rows:
        index = int(row["frame"])
        if previous is not None and index != previous + 1:
            raise ValueError(f"capture frame discontinuity at {index}")
        previous = index
        slots = tuple(int(row[k], 0) for k in ("rx_l", "rx_r", "tx_l", "tx_r"))
        if any(s < -8388608 or s > 8388607 for s in slots):
            raise ValueError(f"expected decoded signed 24-bit slots at {index}")
        yield index, slots[:2], slots[2:]


def compare(rows, max_lag=512):
    stream = frames(rows)
    # A broadband input gives a unique 64-frame stereo fingerprint after warmup.
    prefix = list(itertools.islice(stream, max_lag + 64))
    if len(prefix) < max_lag + 64:
        raise ValueError("capture too short to resolve alignment")
    source = [rx for _, rx, _ in prefix[:64]]
    output = [tx for _, _, tx in prefix]
    matches = [i for i in range(max_lag + 1) if output[i:i+64] == source]
    if len(matches) != 1:
        raise ValueError(f"expected one alignment, found {len(matches)}; check stimulus, mapping and capture")
    lag, = matches
    pending = deque()
    checked = errors = 0
    first_error = None
    for i, rx, tx in itertools.chain(prefix, stream):
        pending.append(rx)
        if len(pending) > lag:
            checked += 1
            if pending.popleft() != tx:
                errors += 1
                if first_error is None:
                    first_error = i
    return lag, checked, errors, first_error


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture")
    parser.add_argument("--max-lag", type=int, default=512, choices=range(0, 4097), metavar="FRAMES")
    args = parser.parse_args()
    with open(args.capture, newline="") as stream:
        result = compare(csv.DictReader(stream), args.max_lag)
    writer = csv.writer(sys.stdout)
    writer.writerow(("lag_frames", "checked_frames", "mismatched_frames", "first_mismatch_frame"))
    writer.writerow(result)
    sys.exit(bool(result[2]))
