"""Emit Q24 gain and 0.1 dB display tables from the Master specification."""
import math

gains = [(p / 50) ** 2 if p <= 50 else 10 ** ((p - 50) * 12 / 1000)
         for p in range(101)]
for name, ctype, values in (
    ("gain_table", "int32_t", [round(g * (1 << 24)) for g in gains]),
    ("db_table", "int16_t", [round(200 * math.log10(g)) if g else 0 for g in gains]),
):
    print(f"static const {ctype} {name}[101] = {{")
    for i in range(0, len(values), 8):
        print("    " + ", ".join(map(str, values[i:i+8])) + ",")
    print("};")
