"""Exercise the real Chromium editor/Copilot entry points with an MTU-23 GATT peer."""
import shutil
import struct

from playwright.sync_api import expect, sync_playwright
from copilot_browser import ORIGIN, Pedal, serve

GATT = """() => {
  const pedal=new EventTarget(), io=new EventTarget();
  pedal.id="test";pedal.name="COMPUTE-0123";
  Object.defineProperty(navigator,"requestMIDIAccess",{value:undefined});
  Object.defineProperty(navigator,"bluetooth",{value:{requestDevice:async options=>{
    if (!navigator.userActivation.isActive || options.filters[0].namePrefix!=="COMPUTE-") throw Error("chooser");
    return pedal;
  }}});
  pedal.gatt={connected:false,async connect(){this.connected=true;return this;},
    async getPrimaryService(uuid){
      if(uuid!=="77cc0001-b177-4cb0-9e45-e681bd6a9c01") throw Error("service");
      return {getCharacteristic:async id=>{
        if(id!=="77cc0002-b177-4cb0-9e45-e681bd6a9c01") throw Error("characteristic");
        return io;
      }};
    },
    disconnect(){this.connected=false;pedal.dispatchEvent(new Event("gattserverdisconnected"));}
  };
  window.unplug=()=>pedal.gatt.disconnect();
  let body=[];
  io.startNotifications=async()=>io;
  io.writeValueWithResponse=async frame=>{
    if(frame.length>20) throw Error("MTU exceeded");
    const header=frame.slice(0,6);
    if(!header[4]) body=[];
    if(header[4]!==body.length) throw Error("offset");
    body.push(...frame.slice(6));
    if(body.length!==header[5]) return;
    const reply=await modelRequest(body);
    for(let i=0;i<reply.length;i+=14){
      header[4]=i;header[5]=reply.length;
      io.value=new DataView(Uint8Array.from([...header,...reply.slice(i,i+14)]).buffer);
      io.dispatchEvent(new Event("characteristicvaluechanged"));
    }
  };
}"""


def run():
    model = Pedal()
    authorized = False
    unchanged = []
    def request(body):
        if body == [0]:
            return [0, 20, *b"BlackBox_972"]
        op, index = body[0], int.from_bytes(body[5:7], "little")
        assert op in (5, 9, 12, 35, 37, 38, 40, 42), op
        status, data = 0, b""
        if op == 9:
            data = bytes([16, 255, 1, 255, 255, 7])
        elif op == 35:
            assert index == 5
            if len(body) == 12:
                unchanged.append(op)
            else:
                state = bytearray(132)
                state[16], state[118] = 0, 10
                data = state
        elif op == 37 and index == 40:
            data = bytes(56)
        elif op == 37:
            data = bytes(18*min(6, 40-index))
        elif op in (40, 42):
            if op == 42 and not authorized:
                status = 18
            else:
                if op == 42:
                    model.tuner = (index & 255) == 2
                data = struct.pack("<BBbH", 2, 69, -2, 442) if model.tuner else bytes(40)
                if op == 40 and len(body) == 11:
                    checksum = 2166136261
                    for value in data:
                        checksum = ((checksum ^ value)*16777619) & 0xffffffff
                    if checksum == int.from_bytes(body[7:], "little"):
                        unchanged.append(op)
                        data = b""
        elif op == 38:
            assert index == 27 and body[11:] == [2, 1]
            status = 18
        return [*body[:7], status, *data]

    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("chromium"))
        page = browser.new_page(viewport={"width": 360, "height": 740}, is_mobile=True, has_touch=True)
        page.route(ORIGIN+"/**", serve)
        page.route("https://raw.githubusercontent.com/**", lambda route: route.abort())
        page.expose_function("modelRequest", request)
        page.add_init_script("("+GATT+")()")
        page.goto(ORIGIN+"/editor.html")
        expect(page.locator("#transport")).to_have_value("Bluetooth")
        page.locator("#connect").tap()
        expect(page.locator("#d-port")).to_have_text("COMPUTE-0123")
        expect(page.locator("#live-clock")).to_have_value("1")
        expect(page.locator("#live-thru")).to_be_checked()
        expect(page.locator("#live-export")).to_be_disabled()
        expect(page.locator("#ir-install")).to_be_disabled()
        page.get_by_text("Manage presets", exact=True).tap()
        page.locator("#live-clock").select_option("2")
        expect(page.locator("#library-status")).to_contain_text("Editor writes")
        page.wait_for_timeout(1200)
        assert 35 in unchanged
        page.locator('a[href="#copilot"]').tap()
        expect(page.locator("#cp-status")).to_contain_text("Bluetooth connected · COMPUTE-0123")
        page.locator("#cp-tuner").tap()
        expect(page.locator("#cp-status")).to_contain_text("Editor writes")
        authorized = True
        page.locator("#cp-tuner").tap()
        expect(page.locator("#cp-note")).to_have_text("A")
        model.tuner = False
        expect(page.locator("#cp-play")).to_be_visible()
        page.wait_for_timeout(500)
        assert 40 in unchanged
        page.evaluate("window.unplug()")
        expect(page.locator("#cp-status")).to_contain_text("Bluetooth disconnected")
        browser.close()
    print("PASS wireless editor and Copilot without Web MIDI, authorization, state sync, tuner and disconnect")


if __name__ == "__main__":
    run()
