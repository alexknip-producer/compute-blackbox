"""Check repository guidance; optionally list evidence for maintenance review."""
import argparse
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def audit():
    skills = sorted(ROOT.glob(".agents/skills/*/SKILL.md"))
    guides = [ROOT/"AGENTS.md", ROOT/"docs/ENGINEERING.md", ROOT/"docs/DSP-INDEX.md", *skills]
    errors = []
    for page in guides:
        text = page.read_text()
        if page.name == "SKILL.md":
            meta = re.match(r"---\nname: ([^\n]+)\ndescription: (.+?)\n---\n", text)
            if not meta or meta[1] != page.parent.name:
                errors.append(f"{page}: missing or inconsistent skill metadata")
        for ref in re.findall(r"\]\(([^ )]+)\)", text):
            path = ref.partition("#")[0]
            if path and "://" not in path and not (page.parent/path).exists():
                errors.append(f"{page.relative_to(ROOT)}: repair link {ref}")
    return errors


def recommendations():
    text = "\n".join(p.read_text() for p in [
        ROOT/"Makefile", *ROOT.glob(".github/workflows/*.yml"), *ROOT.glob("docs/*.md"),
        *ROOT.glob("tools/agent_*.py")])
    print("Review candidates (text search; computed entry points may exist):")
    for test in sorted((ROOT/"tests").iterdir()):
        if test.suffix in (".py", ".mjs") and test.stem not in text:
            print(f"  Trace callers or document a reproducible invocation for tests/{test.name}")
    print("Workflow triggers and permissions:")
    for flow in sorted(ROOT.glob(".github/workflows/*.yml")):
        body = flow.read_text()
        if "contents: write" in body:
            print(f"  Keep PR verification independent of the publishing steps in {flow.name}")
    subprocess.run(["git","diff","--stat","HEAD","--","modules","firmware","sdk"], cwd=ROOT, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--report", action="store_true")
    args = parser.parse_args()
    errors = audit()
    if args.report:
        recommendations()
    if errors:
        raise SystemExit("\n".join(errors))
    print("PASS skill metadata and engineering index links")

