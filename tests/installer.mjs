// SPDX-License-Identifier: GPL-3.0-only
// Exercise the deployed catalog and the browser's connect/install boundary offline.
import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { loadBuild } from "../web/catalog.js";
import { NEW_LAYOUT, OUR_LOADER, Updater } from "../web/pxota.js";

const root = new URL("../web/", import.meta.url);
globalThis.fetch = async path => new Response(await readFile(new URL(path, root)));
for (const version of ["0.1.0", "0.2.0", "0.2.1", "0.2.2"]) {
  const build = await loadBuild(version);
  assert.equal(build.product, "BlackBox_970");
  assert.ok(build.label.includes(version));
}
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
  await assert.rejects(loadBuild("0.1.0"), /SHA-256/);
}
globalThis.fetch = original;

const html = await readFile(new URL("index.html", root), "utf8");
const elements = new Map([...html.matchAll(/ id="([^"]+)"/g)].map(([,id]) => [id, {}]));
const el = id => { assert.ok(elements.has(id), id); return elements.get(id); };
globalThis.document = { getElementById: el };
globalThis.window = { location: { search: "?version=0.2.2" }, addEventListener() {} };
el("firmware-version").options = [...html.matchAll(/<option value="([^"]+)"/g)].map(([,value]) => ({value}));
el("firmware-version").value = "0.1.0";
assert.equal(el("firmware-version").options[0].value, "0.2.2");
let requested, identified, installs = 0;
const access = {};
Object.defineProperty(navigator, "requestMIDIAccess", {value: async args => { requested = args; return access; }});
Updater.prototype.identify = async () => identified;
Updater.prototype.installOn = async () => { installs++; };
const [, entry] = html.match(/<script type="module" src="([^"]+)"/);
await import(new URL(entry, root));
assert.deepEqual([...el("steps").innerHTML.matchAll(/>([^<]+)<\/span>/g)].map(([, label]) => label),
  ["Start", "Verify", "Loader", "Write", "Restart", "Done"]);
assert.equal(el("firmware-version").value, "0.2.2");
await el("firmware-version").onchange();
assert.equal(el("pkgver").textContent, "COMPUTE 0.2.2 dma-start");
assert.equal(el("install").disabled, true);
assert.equal(requested, undefined);
for (const version of [22, 21, 970]) {
  identified = {id: {text: "BlackBox_" + version, model: "BlackBox", version}, name: "USB-Midi"};
  await el("connect").onclick();
  assert.deepEqual(requested, {sysex: true});
  assert.equal(el("d-fw").textContent, identified.id.text);
  assert.equal(el("install").disabled, NEW_LAYOUT(identified.id));
}
globalThis.confirm = () => false;
await el("install").onclick();
assert.equal(installs, 0);
access.onstatechange({port:{state:"disconnected"}});
assert.equal(el("install").disabled, true);
for (const name of ["ota-OpenPocket_900", "ota-foreign_999"]) {
  identified = {id: {text: name, model: name.split("_")[0]}, name: "Update"};
  await el("connect").onclick();
  assert.equal(el("resume").disabled, !OUR_LOADER(identified.id));
}
// A later ordinary release can appear anywhere in the select. An opt-in
// build keeps its explicit link while an unknown/missing link picks latest.
const picker = el("firmware-version");
picker.options.push({value: "0.10.0"});
picker.add = option => picker.options.push(option);
globalThis.Option = class { constructor(text, value) { this.text = text; this.value = value; } };
for (const [query, expected] of [["", "0.10.0"], ["?version=unknown", "0.10.0"],
                                 ["?version=m3-gate-01", "m3-gate-01"]]) {
  window.location.search = query;
  const url = new URL(entry, root);
  url.searchParams.set("scenario", expected + query);
  await import(url);
  assert.equal(picker.value, expected);
}
console.log("PASS: four catalog builds, DMA startup fix link, damaged manifest/FWSC, read-only Connect, V22 guard, cancel, disconnect and resume eligibility");
