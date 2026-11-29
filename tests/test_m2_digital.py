"""Resolve a unique dry stereo sequence and detect a damaged return slot."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from m2_digital import compare


def sample(i):
    return i - 300, 1700 - i


for lag in (0, 32, 64, 128):
    rows = [dict(zip(("frame", "rx_l", "rx_r", "tx_l", "tx_r"),
                     map(str, (i, *sample(i), *sample(i-lag))))) for i in range(1000)]
    assert compare(rows) == (lag, 1000-lag, 0, None)
    rows[850]["tx_r"] = "0"
    assert compare(rows) == (lag, 1000-lag, 1, 850)

for row in rows:
    row.update(dict.fromkeys(("rx_l", "rx_r", "tx_l", "tx_r"), "0"))
try:
    compare(rows)
except ValueError as error:
    assert "alignment" in str(error)
else:
    raise AssertionError("silence must not resolve latency")
print("PASS: synthetic DAT1/DAT0 alignment, continuity and ambiguous input rejection")
