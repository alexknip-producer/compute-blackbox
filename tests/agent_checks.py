"""Regression tests for selection, preset compatibility and the project fast path."""

import importlib.util
import json
import subprocess
import tempfile
import unittest
from pathlib import Path
from shutil import copyfile
from unittest.mock import patch

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("runner", root / "tools/agent_checks.py")
runner = importlib.util.module_from_spec(spec)
spec.loader.exec_module(runner)


class Selection(unittest.TestCase):
    def test_leaf_effect_and_parameter(self):
        src = "modules/pedal-effects/stereotool/"
        expected = {"groups": [], "modules": [src + "module.json"]}
        for name in ("module.json", "module.ui.json", "stereotool.c"):
            self.assertEqual(runner.select([src + name], "auto"), expected)
        self.assertEqual(
            runner.select(["tests/computressor.py"], "auto")["modules"],
            ["modules/pedal-effects/computressor.json"],
        )

    def test_new_effect_build_rule(self):
        # Exercise the real Make pattern with a new manifest and source in an isolated repo.
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            # Copy the graph required by GNU Make including secondary prerequisites.
            subprocess.run(["git", "clone", "-q", "--local", str(root), str(work)], check=True)
            p = work / "modules/pedal-effects"
            for ext in ("json", "c"):
                copyfile(p / f"computressor.{ext}", p / f"new-effect.{ext}")
            self.assertEqual(
                runner.inventory(work)["modules/pedal-effects/new-effect.json"],
                (
                    "modules/pedal-effects/new-effect.c",
                    "build/modules/pedal-effects/new-effect.llfx",
                ),
            )

            new = p / "new-effect.json"
            spec = json.loads(new.read_bytes())
            with patch.object(runner, "ROOT", work):
                with self.assertRaisesRegex(ValueError, "Duplicate module ID"):
                    runner.check_identities(root, ["modules/pedal-effects/new-effect.json"])
                spec["id"] = "0x54455358"
                new.write_text(json.dumps(spec))
                runner.check_identities(root, ["modules/pedal-effects/new-effect.json"])

    def test_release_is_immutable(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            old, new = root / "base", root / "candidate"
            image = new / "build/v1/compute.fwsc"
            image.parent.mkdir(parents=True)
            image.write_bytes(b"v1")
            for tree in (old, new):
                catalog = tree / "web/firmware/v1"
                catalog.mkdir(parents=True)
                (catalog / image.name).write_bytes(image.read_bytes())
                (catalog / "manifest.json").write_text(
                    json.dumps({"packages": [{"file": image.name}]})
                )
            runner.check_release(old, new, image)
            (catalog / image.name).write_bytes(b"mutated")
            with self.assertRaisesRegex(ValueError, "Published release artifact changed"):
                runner.check_release(old, new, image)

    def test_scope_expands(self):
        def groups(name, mode="auto"):
            return set(runner.select([name], mode)["groups"])

        self.assertEqual(groups("docs/BENCH.md"), {"audit"})
        self.assertEqual(groups("web/editor.js"), {"editor", "browser"})
        self.assertIn("distributed", groups("web/firmware/build/file.fwsc"))
        self.assertIn("system", groups("firmware/core/mode.c"))
        self.assertIn("all-modules", groups("modules/pedal-effects/polyharm/yin.h"))
        self.assertIn("system", groups("tests/fixtures/dma-admission/probe.c"))
        self.assertIn("all-modules", groups("sdk/llfx/llfx.h"))
        self.assertIn("release", groups("AGENTS.md", "release"))

    def test_saved_controls(self):
        def effect(names):
            return {
                "id": "0x101",
                "name": "probe",
                "abi_minor": 4,
                "parameters": [{"name": n, "max": 15, "bits": 4} for n in names],
            }

        old = effect(["gain", "mix"])
        runner.compatible(old, effect(["gain", "mix", "dry"]))
        for names in (["mix", "gain"], ["gain", "pitch"], ["a", "b"]):
            with self.assertRaises(ValueError):
                runner.compatible(old, effect(names))
        stable = effect(["gain", "mix"])
        stable["metadata"] = {"stable": {"gain": [8, 4], "mix": [0, 4]}}
        with self.assertRaises(ValueError):
            runner.compatible(old, stable)
        with self.assertRaises(ValueError):
            runner.compatible(old, {**old, "id": "0x102"})


if __name__ == "__main__":
    unittest.main()
