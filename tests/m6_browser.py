# SPDX-License-Identifier: GPL-3.0-only
"""Drive the effect library in headless Chromium against the production SysEx/LLFX host model."""
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
from threading import Thread

from playwright.sync_api import sync_playwright, expect


def main():
    model = subprocess.Popen([sys.executable, "-u", "tests/m5_pedal.py"],
                             env={**os.environ, "PEDAL_MODEL": "build/host/m6-pedal.so"},
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)

    def command(line):
        model.stdin.write(line + "\n")
        model.stdin.flush()
        return json.loads(model.stdout.readline())

    server = ThreadingHTTPServer(("127.0.0.1", 0), partial(SimpleHTTPRequestHandler, directory="web"))
    Thread(target=server.serve_forever, daemon=True).start()
    try:
        with sync_playwright() as pw:
            browser = pw.chromium.launch(executable_path=shutil.which("chromium"))
            page = browser.new_page()
            page.expose_function("modelWire", lambda wire: command("wire " + wire))
            page.add_init_script("""Object.defineProperty(navigator, 'requestMIDIAccess', {value: async () => {
              const input = {id:'in',name:'USB-Midi',state:'connected',async open(){}};
              const output = {id:'out',name:'USB-Midi',state:'connected',async open(){}, async send(frame) {
                const hex = Array.from(frame, x => x.toString(16).padStart(2,'0')).join('');
                const reply = await modelWire(hex);
                input.onmidimessage?.({data:Uint8Array.from(reply.match(/../g) || [], x => parseInt(x,16))});
              }};
              return {inputs:new Map([['in',input]]), outputs:new Map([['out',output]])};
            }});""")
            page.goto(f"http://127.0.0.1:{server.server_port}/editor.html")
            page.locator("#tab-library").click()
            connect = page.get_by_role("button", name="Connect", exact=True)
            connect.click()
            expect(page.locator("#effect-list option")).to_have_text("No installed effects")
            install = page.get_by_role("button", name="Install effect to pedal")
            fold_version = int.from_bytes(Path("web/modules/pedal-effects-v1/SOFT-FOLD.llfx").read_bytes()[16:20], "little")
            bundled = Path("web/modules/pedal-effects-v1/KENTAUR.llfx").read_bytes()
            expected = "KENTAUR · v" + str(int.from_bytes(bundled[16:20], "little"))
            page.locator("summary").filter(has_text="local .llfx").click()
            page.locator("#effect-file").set_input_files(Path("web/modules/pedal-effects-v1/KENTAUR.llfx"))
            install.click()
            expect(page.locator("#effect-list option")).to_have_text(expected)
            assert command("cold") == 1 and command("coldplay")
            page.reload()
            connect.click()
            expect(page.locator("#effect-list option")).to_have_text(expected)
            page.locator("summary").filter(has_text="local .llfx").click()
            page.locator("#effect-file").set_input_files(Path("web/modules/pedal-effects-v1/SOFT-FOLD.llfx"))
            install.click()
            expect(page.locator("#effect-list option")).to_have_text([expected, f"SOFT FOLD · v{fold_version}"])
            assert command("cold") == 1 and command("coldplay")
            page.reload()
            connect.click()
            expect(page.locator("#effect-list option")).to_have_text([expected, f"SOFT FOLD · v{fold_version}"])
            page.locator("#effect-list").select_option(label=f"SOFT FOLD · v{fold_version}")
            page.get_by_role("button", name="Load installed effect").click()
            expect(page.locator("#effect-status")).to_have_text("SOFT FOLD loaded in slot 1.")
            assert command("fold")
            page.locator("#effect-list").select_option(label=expected)
            page.get_by_role("button", name="Remove").click()
            expect(page.locator("#effect-list option")).to_have_text([f"SOFT FOLD · v{fold_version}"])
            assert command("cold") == 1 and command("fold")
            page.get_by_role("button", name="Remove").click()
            expect(page.locator("#effect-list option")).to_have_text("No installed effects")
            assert command("cold") == 0 and command("raw")
            page.locator("#effect-file").set_input_files(Path("build/modules/KENTAUR.llfx"))
            page.get_by_role("button", name="Load effect to RAM").click()
            expect(page.locator("#effect-status")).to_contain_text("loaded in slot 1")
            assert command("cold") == 0
            local = Path("build/modules/KENTAUR.llfx").read_bytes()
            expected = "KENTAUR · v" + str(int.from_bytes(local[16:20], "little"))
            install.click()
            expect(page.locator("#effect-list option")).to_have_text(expected)
            assert command("cold") == 1
            browser.close()
        print("PASS: Chromium, bundled and local install, readback after reconnect, removal and RAM-only load")
    finally:
        model.stdin.close()
        model.wait(timeout=10)
        server.shutdown()
        server.server_close()


if __name__ == "__main__":
    main()
