"""Use the production USB and MTU-23 Bluetooth clients with an event-capable pedal model."""
import shutil
import struct
from time import perf_counter

from playwright.sync_api import expect, sync_playwright
from copilot_browser import ORIGIN, PORTS, packed, serve, WEB
from wireless_editor_browser import GATT


class EventPedal:
    def __init__(self):
        self.rev, self.value, self.scene, self.mask, self.active = 1, 10, 0, 1, 0
        self.token, self.sequence = 0, 0
        self.ops, self.writes = [], []
        self.reply_bytes = 0
        self.move_between_reads = False

    def request(self, body):
        if body == [0]:
            return [0, 20, *b"BlackBox_972"]
        if body == [1]:
            return [1]
        op, index = body[0], int.from_bytes(body[5:7], "little")
        self.ops.append(op)
        data, status = b"", 0
        if op == 9:
            data = bytes([16, 255, 1, 255, 255, 31, 1])
        elif op == 59 and index == 0:
            assert body[7] == 1
            token = int.from_bytes(body[8:12], "little")
            if self.token != token:
                self.token, self.sequence = token, 0
        elif op == 59 and index == 1:
            data = struct.pack("<III", self.sequence, 0, 0)
        elif op == 5:
            data = struct.pack("<IIIB20s", 101, 1, 1, 0, b"Effect A") if index < 12 else b""
        elif op == 35:
            known = int.from_bytes(body[7:11], "little")
            if len(body) == 7 or known != self.rev:
                data = bytearray(132)
                struct.pack_into("<III", data, 0, self.rev, 1, 1)
                data[16:18] = bytes([self.active, self.scene])
                struct.pack_into("<H", data, 26 + 2*self.scene, self.mask)
                struct.pack_into("<I", data, 53, 101)
        elif op == 37:
            data = bytes(56) if index == 40 else struct.pack("<B", 40)+struct.pack("<B17s", 0, b"Preset A")+struct.pack("<B17s", 1, b"Preset B")
        elif op == 36 and body[12] == 3:
            assert bytes(body[13:19]) == struct.pack("<IBB", 101, self.active, self.scene)
            if self.move_between_reads:
                self.move_between_reads = False
                self.value += 1
                self.rev += 1
            if len(body) == 19 or int.from_bytes(body[19:23], "little") != self.value:
                data = struct.pack("<IIBHHB", 11, self.value, 1, self.value, 99, 0)
        elif op == 36:
            assert body[12] == 4
            data = struct.pack("<20sBB12sHHHHBBBB", b"Effect A", 1, 0, b"Gain", 0, 99, 1, self.value, 0, 0, 255, 0)
        elif op == 38:
            kind = index & 0x7fff
            if int.from_bytes(body[7:11], "little") != self.rev:
                status = 5
            elif kind == 1:
                self.value = int.from_bytes(body[-2:], "little")
                self.rev += 1
                self.writes.append(self.value)
            else:
                raise AssertionError(kind)
            if index & 0x8000:
                return [status, *(struct.pack("<IHBH", self.rev, self.mask, self.scene, self.value) if not status else b"")]
        else:
            assert op == 12, op
        self.reply_bytes += 8 + len(data)
        return [*body[:7], status, *data]

    def usb(self, frame):
        if frame == [240,0,50,69,0,0,0,64,127,247]:
            return packed(b"\0\x59\x11" + bytes(3) + b"BlackBox_972".ljust(28,b"\0"))
        if frame[:3] == [240, 0x7d, 76]:
            return []
        wire = sum(v << (7*i) for i,v in enumerate(frame[1:-1]))
        data = wire.to_bytes((len(frame)-2)*7//8, "little")
        reply = bytes(self.request(list(data[6:-1])))
        return packed(b"\0\x59\x49" + bytes([len(reply),0,0]) + reply + bytes([~sum(reply)&255]))

    def emit(self, page, bluetooth, *, skip=0, sequence=None, token=None):
        if sequence is None:
            self.sequence = (self.sequence+1+skip)&65535
            sequence = self.sequence
        data = struct.pack("<BIHI", 1, self.token if token is None else token, sequence, self.rev)
        wire = list(data) if bluetooth else packed(b"\0\x59\x4a"+bytes([len(data),0,0])+data+bytes([~sum(data)&255]))
        page.evaluate("window.pushEditorEvent", wire)
        return len(wire)+(6 if bluetooth else 0)


def verify(browser, bluetooth):
    pedal, errors = EventPedal(), []
    viewport = {"width": 390, "height": 844} if bluetooth else {"width": 1280, "height": 900}
    page = browser.new_page(viewport=viewport, is_mobile=bluetooth, has_touch=bluetooth)
    page.on("pageerror", lambda e: errors.append(str(e)))
    page.route(ORIGIN+"/**", serve)
    catalog = (WEB/"modules/catalog.json").read_bytes()
    page.route("https://raw.githubusercontent.com/**", lambda route: route.fulfill(body=catalog,content_type="application/json"))
    if bluetooth:
        page.expose_function("modelRequest", pedal.request)
        page.add_init_script("window.modern=true;("+GATT+")()")
    else:
        page.expose_function("modelWire", pedal.usb)
        page.add_init_script("("+PORTS+")()")
    page.goto(ORIGIN+"/editor.html")
    page.locator("#connect").click()
    if bluetooth:
        page.wait_for_function("typeof window.decide==='function'")
        page.evaluate("window.decide(1)")
    page.wait_for_function("document.querySelector('[data-slot=\"0\"] .tsel')!==null")
    if bluetooth and not page.locator("#block").is_visible():
        page.locator('[data-slot="0"] .tsel').tap()
    slider = page.get_by_role("slider", name="Gain", exact=True)
    expect(slider).to_have_value("10")
    for _ in range(60):
        if pedal.token:
            break
        page.wait_for_timeout(20)
    assert pedal.token
    slider.focus()
    page.evaluate("window.initialControl=document.activeElement")
    times, wire_bytes = [], 0
    replies_before = pedal.reply_bytes
    sample_window = perf_counter()
    for value in (24, 31, 42, 55, 62):
        pedal.rev, pedal.value = pedal.rev+1, value
        # A second physical movement between ED_STATE and ED_SLOT must not starve reads.
        pedal.move_between_reads = value == 31
        start = perf_counter()
        wire_bytes += pedal.emit(page, bluetooth, skip=int(value == 42))
        page.wait_for_function(f"window.initialControl.value==={str(value + int(value == 31))!r}", timeout=650)
        times.append(1000*(perf_counter()-start))
        page.wait_for_timeout(65 if bluetooth else 35)
    elapsed = perf_counter()-sample_window
    replies = pedal.reply_bytes-replies_before
    assert not pedal.writes
    assert page.evaluate("window.initialControl===document.querySelector('#block input[type=range]')")
    baseline = pedal.ops.count(35)
    pedal.emit(page, bluetooth, sequence=pedal.sequence-1)
    pedal.emit(page, bluetooth, sequence=pedal.sequence+1, token=pedal.token^1)
    page.wait_for_timeout(115)
    assert pedal.ops.count(35) <= baseline+1, pedal.ops
    pedal.active, pedal.rev = 1, pedal.rev+1
    pedal.emit(page, bluetooth)
    expect(page.locator("#live-presets")).to_have_value("1")
    pedal.scene, pedal.mask, pedal.rev = 2, 0, pedal.rev+1
    pedal.emit(page, bluetooth)
    expect(page.locator("#live-scenes button").nth(2)).to_have_attribute("aria-pressed", "true")
    expect(page.locator('[data-slot="0"] .pw')).to_have_text("Bypassed")
    # Edit the very same slider after an in-place scene change.
    slider.press("ArrowRight")
    expect(slider).to_have_value("63")
    page.wait_for_function("!document.querySelector('#block [aria-busy]')")
    assert pedal.writes == [63], pedal.writes
    # Without an event, polling still corrects the editor.
    pedal.value, pedal.rev = 78, pedal.rev+1
    expect(slider).to_have_value("78", timeout=2500)
    # Concurrent writes against a newly changed scene must not hit that scene.
    pedal.scene, pedal.rev = 1, pedal.rev+1
    slider.press("ArrowRight")
    expect(page.locator("#live-scenes button").nth(1)).to_have_attribute("aria-pressed", "true", timeout=2500)
    assert pedal.writes == [63]
    if bluetooth:
        page.locator(".close-effect").tap()
    page.locator("#tab-settings").click()
    expect(page.locator("#sync-timing")).to_contain_text("Missed 1")
    expect(page.locator("#sync-timing")).to_contain_text("Pedal sent")
    old_token=pedal.token
    page.evaluate("window.unplug()")
    expect(page.locator("#live-save")).to_be_disabled()
    if not bluetooth:
        page.evaluate("window.plug()")
    page.locator("#connect").click()
    if bluetooth:
        expect(page.locator("#state")).to_contain_text("Confirm on pedal")
        page.evaluate("window.decide(1)")
    expect(page.locator("#connect")).to_have_text("Disconnect")
    for _ in range(75):
        if pedal.token != old_token:
            break
        page.wait_for_timeout(20)
    assert pedal.token != old_token
    assert not errors, errors
    print(f"{'BLE MTU 23' if bluetooth else 'USB'}: {len(times)/elapsed:.1f} events/s, "
          f"notification-to-control {min(times):.1f}–{max(times):.1f} ms, "
          f"{wire_bytes} notification bytes and {replies} command-reply body bytes for {len(times)} changes")
    page.close()


if __name__ == "__main__":
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("chromium"))
        for bluetooth in (False, True):
            verify(browser, bluetooth)
        browser.close()
