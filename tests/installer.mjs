// SPDX-License-Identifier: GPL-3.0-only
// Exercise the deployed catalog and the browser's connect/install boundary offline.
import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { loadBuild } from "../web/catalog.js";
import { NEW_LAYOUT, matchingLoader, Updater, pack7, unpack7 } from "../web/pxota.js?v=copilot-01";

const root = new URL("../web/", import.meta.url);
globalThis.fetch = async path => new Response(await readFile(new URL(path, root)));
for (const version of ["m6-store-02", "m6-store-01", "m5-dma16-01", "m5-dma32-01", "m5-dma64-01", "m5-kentaur-01", "m4-route-02", "m4-chain-01", "m3-core-04", "m3-core-03", "m3-core-02", "m3-core-01", "0.1.0", "0.2.0", "0.2.1", "0.2.2"]) {
  const build = await loadBuild(version);
  assert.equal(build.product, version === "m6-store-02" ? "BlackBox_972" : version === "m6-store-01" ? "BlackBox_971" : "BlackBox_970");
  assert.ok(build.label.includes(version));
}
assert.equal((await loadBuild("m9-ble-isolate-01")).label, "COMPUTE 0.2.2 m9-ble-isolate-01");
assert.equal((await loadBuild("m9-ble-02")).label, "COMPUTE 0.2.2 m9-ble-02");
assert.equal((await loadBuild("m9-ble-01")).label, "COMPUTE 0.2.2 m9-ble-01");
assert.equal((await loadBuild("m3-gate-01")).label, "COMPUTE 0.2.2 m3-gate-01");
assert.equal((await loadBuild("bench-perf-48000-64")).label, "COMPUTE 0.2.2 bench-perf-48000-64");
await assert.rejects(loadBuild("bench-trace-48000-16"));
const original = globalThis.fetch;
for (const ext of ["json", "fwsc"]) {
  globalThis.fetch = async path => {
    const bytes = new Uint8Array(await (await original(path)).arrayBuffer());
    if (path.endsWith(ext)) bytes[0] ^= 1;
    return new Response(bytes);
  };
  await assert.rejects(loadBuild("m5-kentaur-01"), /SHA-256/);
}
globalThis.fetch = original;

const html = await readFile(new URL("index.html", root), "utf8");
const pageElements=source=>new Map([...source.matchAll(/ id="([^"]+)"/g)].map(([,id]) => [id, {replaceChildren(...items) {this.options=items;}}]));
let elements=pageElements(html);
const el = id => { assert.ok(elements.has(id), id); return elements.get(id); };
globalThis.document = { getElementById: el };
globalThis.window = { location: { search: "" }, addEventListener() {}, setInterval() {} };
globalThis.location = window.location;
const picker = el("firmware-version");
picker.options = [];
picker.add = option => picker.options.push(option);
globalThis.Option = class { constructor(text, value) { this.text = text; this.value = value; this.style = {}; } };
let requested, identified, installs = 0;
const input = { id: "in", name: "USB-Midi", open() {} };
const output = { id: "out", name: input.name, open() {} };
const access = {inputs: new Map([[input.id, input]]), outputs: new Map([[output.id, output]])};
const frames = [];
let capabilities = 143;
let rejectCommit = false, installed = false;
const recorded = [0x24,1,0,0, 2,0,0,0, 1,0,0,0, 0, ...new TextEncoder().encode("KENTAUR"), ...Array(13).fill(0)];
output.send = frame => {
  let reply;
  if (frame.length === 10 && frame[7] === 0x40) {
    reply = new Array(34).fill(0);
    reply.splice(1, 2, 0x59, 0x11);
    reply.splice(6, identified.id.text.length, ...new TextEncoder().encode(identified.id.text));
  } else {
    const d = unpack7(frame.slice(1, -1));
    assert.deepEqual(d.slice(0, 3), [0, 0x59, 0x48]);
    frames.push(d);
    const body = [...d.slice(6,13), Number(rejectCommit && d[6] === 3)];
    if (d[6] === 9) body.push(16,capabilities,0,capabilities===143 ? 1 : 0);
    if (d[6] === 4) installed = true;
    if (d[6] === 6) installed = false;
    if (d[6] === 5 && installed) body.push(...recorded);
    reply = [0, 0x59, 0x49, body.length, 0, 0, ...body, ~body.reduce((a, b) => a + b, 0) & 255];
  }
  input.onmidimessage({data: [0xf0, ...pack7(reply), 0xf7]});
};
Object.defineProperty(navigator, "requestMIDIAccess", {value: async args => { requested = args; return access; }});
Updater.prototype.identify = async () => identified;
Updater.prototype.installOn = async () => { installs++; };
const [, entry] = html.match(/<script type="module" src="([^"]+)"/);
await (await import(new URL(entry, root))).ready;
assert.deepEqual([...el("steps").innerHTML.matchAll(/>([^<]+)<\/span>/g)].map(([, label]) => label),
  ["Start", "Verify", "Loader", "Write", "Restart", "Done"]);
assert.equal(picker.value, "m9-budget-01");
assert.deepEqual(picker.options.map(option => option.value), ["m12-big-02", "m12-big-01", "m12-headroom-01", "m12-universal-01", "m9-cab-recording-01", "m9-cab-fallback-01", "m9-ble-editor-03", "m9-ble-editor-02", "m9-aux-01", "m9-ble-editor-01", "m9-ble-menu-01", "m9-preset-midi-01", "m9-ble-power-01", "m9-ble-bounds-01", "m9-ble-save-01", "m9-ble-isolate-01", "m9-ble-order-01", "m9-scale-diag-01", "m9-unified-01", "m9-tuner-mute-01", "m9-budget-01", "m9-voice-02", "m9-ble-08", "m9-ble-07", "m9-ble-06", "m9-ble-05", "m9-ble-04", "m9-ble-03", "m8-dma-recover-01", "m9-ble-02", "m9-ble-01", "m8-panel-library-01", "m8-midi-router-01", "m8-preset-00-02", "m8-preset-00-01", "m8-tuner-ui-01", "m8-para-shift-01", "m8-snapshot32-02", "m8-snapshot32-01", "m8-raw-input-01", "m8-llfx-meta-01", "m8-stimm-auto-01", "m8-context-fx-01", "m8-live-feet-01", "m8-nam-diag-01", "m8-pitsch-05", "m8-stimm-01", "m8-micro-01", "m8-storage-01", "m8-about-01", "m8-autotap-01", "m8-classic-01", "m8-pitsch-04", "m8-tap-01", "m8-env-01", "m8-nam-01", "m8-pitsch-03", "m8-pitsch-02", "m8-sram-01", "m8-stutter-01", "m8-sync-01", "m8-cab-02", "m8-usb-01", "m8-category-01", "m8-asrc-01", "m8-reliable-01", "m8-keys-01", "m8-polyharm-01", "m8-clock-01", "m8-tails-01", "m8-wet-01", "m8-freeze-01", "m8-bypass-04", "m8-bypass-03", "m8-bypass-02", "m8-bypass-01", "m8-copilot-01", "m8-groups-01", "m8-ir-01", "m8-stage-01", "m8-pitch-01", "m8-preset-01", "m8-move-01", "m8-dma-02", "m8-load-01", "m8-live-11", "m8-live-10", "m8-live-09", "m8-live-08", "m8-live-07", "m8-live-06", "m8-live-05", "m8-live-04", "m8-live-03", "m8-live-02", "m8-tempo-01", "m8-direct-01", "m8-live-01", "m8-slots-01", "m8-panel-03", "m8-panel-02", "m8-panel-01", "m8-dma-01", "m8-llfx-04", "m8-ui-03", "m8-ui-02", "m8-cab-01", "m8-ui-01", "m6-usb-01", "m6-wet-02", "m6-wet-01", "m6-chain-01", "m6-store-02", "m6-store-01", "m5-dma16-01", "m5-dma32-01", "m5-dma64-01", "m5-kentaur-01", "m4-route-02", "m4-chain-01", "m3-core-04", "m3-core-03", "m3-core-02", "m3-core-01", "0.2.2", "0.2.1", "0.2.0", "0.1.0"]);
assert.equal(el("basic-modules").disabled,false);
el("basic-modules").checked=true;
await el("firmware-version").onchange();
assert.equal(el("basic-modules").checked,true);
el("basic-modules").checked=false;
assert.equal(el("pkgver").textContent, "COMPUTE 0.2.2 m9-budget-01");
assert.equal(el("install").disabled, true);
assert.equal(requested, undefined);
for (const version of [22, 21, 970]) {
  identified = {id: {text: "BlackBox_" + version, model: "BlackBox", version}, name: input.name, inputId: input.id, outputId: output.id};
  await el("connect").onclick();
  assert.deepEqual(requested, {sysex: true});
  assert.equal(el("d-fw").textContent, identified.id.text);
  assert.equal(el("install").disabled, NEW_LAYOUT(identified.id) || version === 21);
  assert.equal(frames.length,0);
}
assert.equal((await loadBuild("m8-cab-01")).product, "BlackBox_972");
assert.equal((await loadBuild("m8-ui-02")).product, "BlackBox_972");
assert.doesNotMatch(html.match(/<input[^>]+id="basic-modules"[^>]*>/)[0],/checked/);
identified={id:{text:"BlackBox_972",model:"BlackBox",version:972},name:input.name,inputId:input.id,outputId:output.id};
await el("connect").onclick();
const dialog=el("storage-confirm");
dialog.showModal=()=>{
  assert.equal(el("confirm-title").textContent,"Clear presets & user space?");
  assert.equal(el("save-first").checked,true);
  assert.equal(el("backup").disabled,true);
  assert.equal(el("install").disabled,true);
  dialog.returnValue="cancel";
  dialog.onclose();
};
await el("clear").onclick();
assert.equal(frames.length,0);
assert.equal(el("storage-status").textContent,"Cancelled.");
globalThis.confirm = () => false;
await el("install").onclick();
assert.equal(installs, 0);
access.onstatechange({port:{state:"disconnected"}});
assert.equal(el("install").disabled, true);
for (const name of ["ota-OpenPocket_900", "ota-OpenPocket_901", "ota-OpenPocket_902", "ota-foreign_999"]) {
  identified = {id: {text: name, model: name.split("_")[0]}, name: "Update"};
  await el("connect").onclick();
  assert.equal(el("resume").disabled, !matchingLoader(identified.id, "BlackBox_972"));

}
for (const [query, expected] of [["?version=m12-big-02", "m12-big-02"], ["?version=m12-big-01", "m12-big-01"], ["?version=m12-headroom-01", "m12-headroom-01"], ["?version=m12-universal-01", "m12-universal-01"], ["?version=m9-cab-recording-01", "m9-cab-recording-01"], ["?version=m9-cab-fallback-01", "m9-cab-fallback-01"], ["?version=m9-ble-editor-03", "m9-ble-editor-03"], ["?version=m9-ble-editor-02", "m9-ble-editor-02"], ["?version=m9-aux-01", "m9-aux-01"], ["?version=m9-ble-editor-01", "m9-ble-editor-01"], ["?version=m9-ble-menu-01", "m9-ble-menu-01"], ["?version=m9-preset-midi-01", "m9-preset-midi-01"], ["?version=m9-ble-power-01", "m9-ble-power-01"], ["?version=m9-ble-bounds-01", "m9-ble-bounds-01"], ["?version=m9-ble-save-01", "m9-ble-save-01"], ["?version=m9-ble-isolate-01", "m9-ble-isolate-01"], ["?version=m9-ble-order-01", "m9-ble-order-01"], ["?version=m9-scale-diag-01", "m9-scale-diag-01"], ["?version=m9-unified-01", "m9-unified-01"], ["?version=m9-tuner-mute-01", "m9-tuner-mute-01"], ["?version=m9-budget-01", "m9-budget-01"], ["?version=m9-voice-02", "m9-voice-02"], ["?version=m9-ble-08", "m9-ble-08"], ["?version=m9-ble-07", "m9-ble-07"], ["?version=m9-ble-06", "m9-ble-06"], ["?version=m9-ble-05", "m9-ble-05"], ["?version=m9-ble-04", "m9-ble-04"], ["?version=m9-ble-03", "m9-ble-03"], ["?version=m9-ble-02", "m9-ble-02"], ["?version=m9-ble-01", "m9-ble-01"], ["?version=m8-nam-diag-01", "m8-nam-diag-01"], ["?version=m5-dma32-01", "m5-dma32-01"], ["?version=m5-dma64-01", "m5-dma64-01"], ["?version=m5-kentaur-01", "m5-kentaur-01"], ["?version=m4-route-02", "m4-route-02"], ["?version=m4-chain-01", "m4-chain-01"], ["?version=m3-core-04", "m3-core-04"], ["?version=m3-core-03", "m3-core-03"], ["?version=m3-core-02", "m3-core-02"], ["?version=m3-core-01", "m3-core-01"], ["?version=unknown", "m9-budget-01"],
                                 ["?version=0.2.2", "0.2.2"], ["?version=m3-gate-01", "m3-gate-01"]]) {
  picker.options = [];
  window.location.search = query;
  const url = new URL(entry, root);
  url.searchParams.set("scenario", expected + query);
  await (await import(url)).ready;
  assert.equal(picker.value, expected);
}
assert(!elements.has("live-controls"));
assert.match(html,/href="editor.html"/);
const editorHtml=await readFile(new URL("editor.html",root),"utf8");
assert.match(editorHtml,/href="index.html"/);
elements=pageElements(editorHtml);
assert(!elements.has("firmware-version"));
const slots = el("effect-slot");
slots.options = [{}, {}];
slots.replaceChildren = (...items) => { slots.options = items; };
const list = el("effect-list");
list.replaceChildren = () => { list.options = []; list.value = ""; };
list.add = option => { if (!list.options.length) list.value = option.value; list.options.push(option); };
el("bundled-effect").href = editorHtml.match(/id="bundled-effect" href="([^"]+)"/)[1];
el("effect-slot").value = "1";
el("effect-route").value = "serial";
el("effect-file").files = [];

identified={id:{text:"BlackBox_970",model:"BlackBox",version:970},name:input.name,inputId:input.id,outputId:output.id};
await import(new URL(editorHtml.match(/<script type="module" src="([^"]+)"/)[1],root));
await el("connect").onclick();
const btn = el("load-effect");
const bytes = new Uint8Array(await readFile(new URL(el("bundled-effect").href, root)));
assert.equal(btn.disabled,true);
assert.equal(el("legacy-file-note").hidden,false);
el("effect-slot").value = "2";
el("effect-route").value = "parallel";
el("effect-file").files = [new File([bytes], "My build.llfx")];
el("effect-file").onchange();
await btn.onclick();
assert.deepEqual(frames[0].slice(13, -1), [1, 1]);
assert.match(el("effect-status").textContent, /My build.llfx loaded in slot 2/);
rejectCommit = true;
await btn.onclick();
assert.match(el("effect-status").textContent, /Load stopped.*invalid LLFX/);
assert.equal(btn.disabled, false);
frames.length = 0;
identified.inputId = "different";
await btn.onclick();
assert.match(el("effect-status").textContent, /Reconnect/);
assert.equal(frames.length, 0);
assert.equal(btn.disabled, true);
identified.inputId = input.id;
await el("connect").onclick();
identified.id = {text:"BlackBox_971", model:"BlackBox", version:971};
await el("connect").onclick();
assert.equal(list.options[0].text, "No installed effects");
assert.equal(el("remove-effect").disabled, true);
assert.equal(el("persist-effect").disabled, false);
await el("persist-effect").onclick();
assert.equal(list.options[0].text, "KENTAUR · v2");
assert.equal(el("remove-effect").disabled, false);
await el("remove-effect").onclick();
assert.equal(list.options[0].text, "No installed effects");
assert.equal(el("remove-effect").disabled, true);
identified.id = {text:"BlackBox_972", model:"BlackBox", version:972};
await el("connect").onclick();
el("effect-file").files=[];
el("effect-file").onchange();
el("effect-slot").value="1";
el("effect-route").value="serial";
frames.length=0;
rejectCommit=false;
const loading = btn.onclick();
assert.ok(btn.disabled && el("connect").disabled);
await btn.onclick();
await loading;
assert.match(el("effect-status").textContent, /KENTAUR.llfx loaded in slot 1/);
assert.deepEqual(frames[0].slice(13, -1), [0, 0]);
assert.deepEqual(frames.filter(f => f[6] === 2).flatMap(f => f.slice(13, -1)), [...bytes]);
assert.equal(frames.filter(f => f[6] === 3).length, 1);
assert.equal(input.onmidimessage, null);
frames.length = 0;
globalThis.fetch = async () => new Response(new Uint8Array(120));
await btn.onclick();
assert.match(el("effect-status").textContent, /SHA-256/);
assert.equal(frames.length, 0);
globalThis.fetch = original;
assert.equal(slots.options.length, 16);
assert.equal(el("load-chain").disabled, false);
frames.length = 0;
await el("load-chain").onclick();
assert.match(el("effect-status").textContent, /KENTAUR → MISTRESS → DIGITAL DELAY/);
assert.deepEqual(frames.filter(f => f[6] !== 2).map(f => f[6]), [1, 8]);
const bundle = Buffer.from(frames.filter(f => f[6] === 2).flatMap(f => f.slice(13,-1)));
let pos = 0;
for (const name of ["KENTAUR", "MISTRESS", "DIGITAL DELAY"]) {
  assert.equal(bundle.toString("ascii", pos+40, bundle.indexOf(0,pos+40)), name);
  if (name === "DIGITAL DELAY") assert.equal(bundle[pos+35], 1);
  pos += bundle.readUInt32LE(pos+8);
}
assert.equal(pos, bundle.length);
capabilities=255; // Dry/Wet and tempo support predate switchable tails.
await el("connect").onclick();
frames.length=0;
await el("load-chain").onclick();
assert.equal(el("effect-status").textContent,"Active in RAM: KENTAUR → MISTRESS.");
const pair=Buffer.from(frames.filter(f=>f[6]===2).flatMap(f=>f.slice(13,-1)));
assert.equal(pair.length,pair.readUInt32LE(8)+pair.readUInt32LE(pair.readUInt32LE(8)+8));
el("effect-slot").value = "3";
slots.onchange();
assert.equal(el("effect-route").value, "serial");
assert.equal(el("effect-route").disabled, true);
await el("clear-slot").onclick();
assert.equal(frames.at(-1)[6], 10);
assert.equal(frames.at(-1)[11], 2);
console.log("PASS separate installer and editor, protected firmware updates, bundled/local LLFX and serial chain transactions");
