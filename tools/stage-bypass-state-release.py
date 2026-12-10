"""Stage the tested firmware and the retained-state ROTORMASCHINE together."""
from pathlib import Path
import hashlib
import json

version = "m12-bypass-state-01"
out = Path("build", version)
release = Path("web/firmware", version)
release.mkdir(parents=True, exist_ok=True)
manifest = (out / "manifest.json").read_bytes()
package, = json.loads(manifest)["packages"]
def digest(data):
    return hashlib.sha256(data).hexdigest()

def stage(path, data):
    if path.exists() and path.read_bytes() != data:
        raise ValueError(f"{path} already contains a different immutable build")
    path.write_bytes(data)

fw = (out / package["file"]).read_bytes()
assert len(fw) == package["size"] and digest(fw) == package["sha256"]
stage(release / "manifest.json", manifest)
stage(release / package["file"], fw)
catalog = Path("web/catalog.js")
source = catalog.read_text(encoding="utf-8")
entry = f'  {{ version: latestM12Version, series: "M12", title: "Experimental M12 · Retained bypass control state", digest: "{digest(manifest)}" }},'
if version not in source:
    source = source.replace('export const latestM12Version = "m12-dma-policy-01";',
                            'export const latestM12Version = "'+version+'";')
    source = source.replace('  { version: latestM12Version, series: "M12", title: "Experimental M12 · Event-driven MINIMAL DMA"',
                            '  { version: "m12-dma-policy-01", series: "M12", title: "Experimental M12 · Event-driven MINIMAL DMA"')
    source = source.replace("const builds = [", "const builds = [\n"+entry)
    assert version in source and entry in source
    catalog.write_text(source, encoding="utf-8", newline="\n")
library = Path("web/modules/catalog.json")
data = json.loads(library.read_bytes())
module = Path("build/modules/pedal-effects/rotormaschine.llfx").read_bytes()
row, = [r for r in data["modules"] if r["id"] == int.from_bytes(module[12:16], "little")]
row.update(version=int.from_bytes(module[16:20], "little"), sha256=digest(module), packageBytes=len(module),
           stateBytes=int.from_bytes(module[26:28], "little") + 65536*int.from_bytes(module[38:40], "little"))
assert row["version"] == 2
(library.parent / row["file"]).write_bytes(module)
library.write_text(json.dumps(data, ensure_ascii=False, indent=2)+"\n", encoding="utf-8", newline="\n")
