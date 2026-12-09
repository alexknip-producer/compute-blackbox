"""Emit Q24 gain and 0.1 dB display tables from the Master specification."""
import math

gains = [(p / 100) ** 2 for p in range(101)]
ranges = [-12, -6, 0, 6, 12]
for name, ctype, values in (
    ("range_factor", "uint32_t", [round(10 ** (db / 20) * (1 << 40) / 10000) for db in ranges]),
    ("db_table", "int16_t", [round(200 * math.log10(g)) if g else 0 for g in gains]),
):
    print(f"static const {ctype} {name}[{len(values)}] = {{")
    for i in range(0, len(values), 8):
        print("    " + ", ".join(map(str, values[i:i+8])) + ",")
    print("};")
