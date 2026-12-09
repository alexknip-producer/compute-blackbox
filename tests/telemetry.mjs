// SPDX-License-Identifier: GPL-3.0-only
import assert from "node:assert/strict";
import {firmwareInstalled, bindTelemetryPreference} from "../web/telemetry.js?v=installation-statistics-01";
import {upload} from "../web/llfx.js";
import {pack7, unpack7} from "../web/pxota.js";

const preferences = new Map(), pending = [], events = [];
const file = new Uint8Array(68);
file.set(new TextEncoder().encode("LLFX"));
const header = new DataView(file.buffer);
header.setUint32(12, 0x4b4c4f4e, true);
header.setUint32(16, 5, true);
globalThis.localStorage = {getItem: key => preferences.get(key), setItem: (key, value) => preferences.set(key, value)};
let listener;
globalThis.window = {addEventListener: (type, cb) => { if (type === "storage") listener = cb; }};
const originalTimer = globalThis.setTimeout;
globalThis.setTimeout = cb => pending.push(cb);
let result = 200;
globalThis.fetch = async (url, options) => {
  assert.match(url, /^https:\/\/compute-telemetry\..*\/event$/);
  assert.equal(options.credentials, "omit");
  assert.equal(options.referrerPolicy, "no-referrer");
  events.push(JSON.parse(options.body));
  if (result === "offline") throw new Error("offline");
  return {status: result};
};
const flush = async () => { while (pending.length) await pending.shift()(); };
const ok = Uint8Array.of(0);
let reply;
const usb = {
  send(frame) {
    const body = [...unpack7(frame.slice(1,-1)).slice(6,13), 0];
    reply = [240,...pack7([0,89,73,8,0,0,...body,~body.reduce((a,b)=>a+b,0)&255]),247];
    return true;
  },
  async read() { return reply; }
};
let fail = false;
const ble = {wirelessLibrary: true, uploadChunk: 63, async exchange(h) { return fail && h[0] === 4 ? Uint8Array.of(8) : ok; }};

try {
  assert.equal(events.length, 0);
  await upload(usb, file, 1, false, true);
  await upload(ble, file, 1, false, true, {installed:[{id:0x4b4c4f4e}]});
  await upload(usb, file); // Volatile activation.
  fail = true;
  await assert.rejects(upload(ble, file, 1, false, true));
  fail = false;
  const controller = new AbortController();
  await assert.rejects(upload(ble, file, 1, false, true, {
    signal: controller.signal, progress: done => { if (done) controller.abort(); }
  }));
  assert.equal(events.length, 0);
  await flush();
  assert.deepEqual(events.map(({id,...event})=>event), [
    {type:"llfx_install", version:"5", module:"0x4b4c4f4e"},
    {type:"llfx_update", version:"5", module:"0x4b4c4f4e"}
  ]);
  assert.notEqual(events[0].id, events[1].id);
  assert.match(events[0].id, /^[0-9a-f]{8}-[0-9a-f-]{27}$/);
  result = "offline";
  firmwareInstalled("m12-master-range-01");
  await pending.shift()();
  result = 503;
  await pending.shift()();
  result = 200;
  await flush();
  assert.deepEqual(events.slice(2), [events[2],events[2],events[2]]);
  assert.equal(events[2].module, null);
  const control = {};
  bindTelemetryPreference(control);
  assert.equal(control.checked, true);
  firmwareInstalled("0.2.2"); // Already queued when the user opts out.
  control.checked = false;
  control.onchange();
  await upload(usb, file, 1, false, true);
  await flush();
  assert.equal(events.length, 5);
  preferences.clear();
  listener({key:null});
  assert.equal(control.checked, true);
} finally {
  globalThis.setTimeout = originalTimer;
}
console.log("PASS USB and BLE installation, update, no-op, failure, cancellation, retry UUID and opt-out");
