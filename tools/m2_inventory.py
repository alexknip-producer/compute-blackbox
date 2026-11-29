"""Print the M2 package, executable and memory inventory after make check bench."""
import csv
import hashlib
import json
from pathlib import Path
import sys


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


out = Path("build")
writer = csv.writer(sys.stdout, lineterminator="\n")
writer.writerow(("build", "wire_product", "file", "fwsc_sha256", "manifest_sha256",
                 "app_sha256", "elf_sha256", "ota_sha256", "fwsc_bytes", "app_bytes",
                 "main_ram_bytes", "ram_text_bytes", "noinit_bytes"))
directories = [out] + [out / f"bench-{profile}-{rate}-{n}" for profile in ("perf", "trace")
                       for rate in (44100, 48000) for n in (64, 32, 16)]
for directory in directories:
    manifest = directory / "manifest.json"
    meta = json.loads(manifest.read_text())
    pkg, = meta["packages"]
    fwsc = directory / pkg["file"]
    app = directory / f"COMPUTE-{meta['label'].split()[1]}.bin"
    sections, addresses = {}, {}
    for line in (directory / "app-sections.txt").read_text().splitlines():
        fields = line.split()
        if len(fields) > 2 and fields[1].startswith("."):
            sections[fields[1]] = int(fields[2], 16)
            addresses[fields[1]] = int(fields[3], 16)
    ram_used = addresses[".bss"] + sections[".bss"] - addresses[".data"]
    assert digest(fwsc) == pkg["sha256"] and fwsc.stat().st_size == pkg["size"]
    writer.writerow((meta["label"], pkg["product"], fwsc.name, digest(fwsc), digest(manifest),
                     digest(app), digest(directory / "compute.elf"), digest(directory / "ota.bin"),
                     pkg["size"], app.stat().st_size, ram_used,
                     sections[".ram_text"], sections[".noinit"]))
