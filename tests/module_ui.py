"""Generate an unrelated sequence module with interleaved steps and layout groups."""
import json
from pathlib import Path
import sys
import tempfile

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"sdk/llfx"))
from build import build, module_metadata

def param(name, maximum):
    return {"name": name, "min": 0, "max": maximum, "default": 0, "step": 1}

steps = [f"Cell {i}" for i in range(16)]
spec = {"abi_minor": 4, "name":"UI PROBE", "id":"0x55495052", "version":1,
        "state_bytes":16, "latency_frames":0, "metadata":{"sequence_controls":True},
        "factory_patterns":[[i-8 for i in range(16)] for _ in range(4)],
        "parameters":[param("Motion",2), *[param(n,48) for n in reversed(steps[:8])],
                      param("Bank",4), dict(param("Trigger",1),unit="retrig"),
                      *[param(n,48) for n in reversed(steps[8:])]]}
ui = {"sequence":{"pattern":"Bank","steps":steps},
      "sections":[{"title":"Performance","fields":["Bank"]},{"title":"More","kind":"advanced","fields":["Motion"]}],
      "controls":{"Motion":{"editable":["Bank",4],"limit":[["Bank",4],1]},
                  "Trigger":{"editable":False}}}
for invalid in [dict(ui, sections=[{"title":"Oops","fields":["Missing"]}]),
                dict(ui, sequence={"pattern":"Bank","steps":[steps[0]]*16}),
                dict(ui, controls={"Motion":{"limit":[["Bank",4],3]}})]:
    try: module_metadata(spec,invalid)
    except ValueError: pass
    else: raise AssertionError("invalid UI accepted")
with tempfile.TemporaryDirectory() as tmp:
    folder=Path(tmp)
    (folder/"module.json").write_text(json.dumps(spec))
    (folder/"module.ui.json").write_text(json.dumps(ui))
    (folder/"probe.c").write_text("void llfx_process(void *s, int *b, unsigned n, const unsigned char *p) {}\n")
    build(folder/"module.json", folder/"probe.c", Path(sys.argv[1]), [], None)
