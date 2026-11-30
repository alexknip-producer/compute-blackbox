// SPDX-License-Identifier: GPL-3.0-only
// Adapted from the pinned browser installer. Connect and reconnect only identify the pedal.
import { NEW_LAYOUT, IS_OTA, matchingLoader, m6SourceOK } from "./pxota.js?v=copilot-01";
import { loadBuild, installerChoices, latestPublicVersion } from "./catalog.js?v=m8-polyharm-01";

import {pedalSession,usePedal} from "./pedal-session.js?v=copilot-01";
const $ = id => document.getElementById(id);
const STEPS = ["start", "verify", "loader", "write", "reboot", "done"];
const labels = ["Start", "Verify", "Loader", "Write", "Restart", "Done"];
let stepAt = -1;
function drawSteps() {
  $("steps").innerHTML = labels.map((s, i) =>
    `<span class="${i < stepAt ? "done" : i === stepAt ? "on" : ""}">${s}</span>`).join("");
}
function progress(kind, n) {
  const k = STEPS.indexOf(kind);
  if (k >= 0 && k !== stepAt) { stepAt = k; drawSteps(); }
  const est = kind === "verify" ? 40 : kind === "write" ? 2700 : 0;   // requests: step 1 ~30, step 2 ~2 x 1300
  const base = { start: 0, verify: 2, loader: 8, write: 12, reboot: 96, done: 100 }[kind] ?? 0;
  const span = kind === "verify" ? 6 : kind === "write" ? 84 : 0;
  const pct = base + (est && typeof n === "number" ? Math.min(1, n / est) * span : 0);
  $("bar").style.width = pct.toFixed(1) + "%";
}

const picker = $("firmware-version");
let updater, device, build;
let writing = false, probing = false, selection = 0;

function log(text) {
  $("log").textContent += "[" + new Date().toLocaleTimeString() + "] " + text + "\n";
  $("log").scrollTop = $("log").scrollHeight;
}
const hasStore = id => ["BlackBox_971", "BlackBox_972"].includes(id?.text);
const session=pedalSession(log, ()=>{
  if (writing || probing) return;
  device=null; $("state").textContent="Check USB connection"; render();
});
function render() {
  const id = device?.id;
  const loader = id && IS_OTA(id);
  const blocked = id && NEW_LAYOUT(id);
  $("connect").disabled = writing || probing || !navigator.requestMIDIAccess;
  picker.disabled = writing;
  $("devinfo").hidden = !id;
  $("bbwarn").hidden = !blocked;
  $("install").hidden = !!loader;
  $("m6-bridge").hidden = !id || loader || blocked || m6SourceOK(id, build?.product);
  $("install").disabled = writing || probing || !build || id?.model !== "BlackBox" || blocked || !m6SourceOK(id, build?.product);
  $("resume").hidden = !loader;
  $("resume").disabled = writing || probing || !build || !loader || !matchingLoader(id, build?.product);
  if (device) {
    $("d-model").textContent = loader ? "Loader" : "M-VAVE Black Box";
    $("d-fw").textContent = id.text;
    $("d-port").textContent = device.name;
  }
}
async function loadManifest() {
  const token = ++selection;
  build = null;
  $("pkgver").textContent = "Checking SHA-256…";
  $("msg").textContent = "";
  render();
  try {
    const verified = await loadBuild(picker.value);
    if (token !== selection) return;
    build = verified;
    $("pkgver").textContent = verified.label;
    log(verified.label + " · SHA-256 " + verified.sha256);
  } catch (error) {
    if (token !== selection) return;
    $("pkgver").textContent = "Package verification failed";
    $("msg").textContent = error.message;
  }
  render();
}
async function connect() {
  if (probing || writing) return;
  probing = true;
  device = null;
  render();
  $("state").textContent = "Searching…";
  try {
    updater=await session.open();
    device = await usePedal(()=>updater.identify());
    $("state").textContent = device ? "Connected" : "Pedal not found";
    log(device ? device.id.text + " · " + device.name : "No response" + updater.seen());
  } catch (error) {
    $("state").textContent = "MIDI error";
    $("msg").textContent = error.message;
  } finally {
    probing = false;
    render();
  }
}
async function install(resume) {
  if (writing || probing || !device || !build) return;
  const selected = device;
  const legacy = hasStore(device.id) && device.id.text > build.product;
  if (!confirm((legacy ? "This rollback erases installed effects. " : "") + (resume ? "Resume writing " : "Write ") + build.label + " to " + selected.id.text + "?")) return;
  writing = true;
  render();
  $("msg").textContent = "";
  $("state").textContent = "Updating";
  progress("start");
  try {
    await usePedal(async()=>{
      const dev = await updater.find();
      if (!dev || dev.id.text !== selected.id.text || dev.name !== selected.name) {
        dev?.link.close();
        throw new Error("The device changed. Reconnect the pedal.");
      }
      if (resume) {
        if (!matchingLoader(dev.id, build.product)) { dev.link.close(); throw new Error("Unknown update loader"); }
        dev.link.close();
        if (!await updater.resume(build.image, build.product, progress)) throw new Error("Update loader disconnected");
      } else {
        await updater.installOn(dev, build.image, build.product, progress);
      }
    });
    $("msg").textContent = "Installed " + build.label + ". Check the version on the pedal display.";
  } catch (error) {
    $("msg").textContent = "Update stopped. " + error.message;
  } finally {
    log($("msg").textContent);
    writing = false;
    await connect();
  }
}
$("nomidi").hidden = !!navigator.requestMIDIAccess;
$("connect").onclick = connect;
$("install").onclick = () => install(false);
$("resume").onclick = () => install(true);
const linkedVersion = new URLSearchParams(window.location.search).get("version");
const choices = installerChoices(linkedVersion);
for (const { version, title } of choices) picker.add(new Option(title, version));
picker.value = choices.some(build => build.version === linkedVersion) ? linkedVersion : latestPublicVersion();
picker.onchange = loadManifest;
window.addEventListener("beforeunload", e => { if (writing) { e.preventDefault(); e.returnValue = ""; } });
drawSteps();
export const ready=loadManifest();
