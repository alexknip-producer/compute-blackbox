// SPDX-License-Identifier: GPL-3.0-only
// Adapted from the pinned browser installer. Connect and reconnect only identify the pedal.
import { Updater, NEW_LAYOUT, IS_OTA, OUR_LOADER } from "./pxota.js";
import { loadBuild } from "./catalog.js?v=m3-gate-01";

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
let access, updater, device, build;
let writing = false, probing = false, selection = 0;

function log(text) {
  $("log").textContent += "[" + new Date().toLocaleTimeString() + "] " + text + "\n";
  $("log").scrollTop = $("log").scrollHeight;
}
function render() {
  const id = device?.id;
  const loader = id && IS_OTA(id);
  const blocked = id && NEW_LAYOUT(id);
  $("connect").disabled = writing || probing || !navigator.requestMIDIAccess;
  picker.disabled = writing;
  $("devinfo").hidden = !id;
  $("bbwarn").hidden = !blocked;
  $("install").hidden = !!loader;
  $("install").disabled = writing || probing || !build || id?.model !== "BlackBox" || blocked;
  $("resume").hidden = !loader;
  $("resume").disabled = writing || probing || !build || !loader || !OUR_LOADER(id);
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
    if (!access) {
      access = await navigator.requestMIDIAccess({ sysex: true });
      updater = new Updater(access, log);
      access.onstatechange = event => {
        if (writing || probing) return;
        if (event.port.state === "disconnected") {
          device = null;
          $("state").textContent = "Check USB connection";
          render();
        }
      };
    }
    device = await updater.identify();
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
  if (!confirm((resume ? "Resume writing " : "Write ") + build.label + " to " + selected.id.text + "?")) return;
  writing = true;
  render();
  $("msg").textContent = "";
  $("state").textContent = "Updating";
  progress("start");
  try {
    const dev = await updater.find();
    if (!dev || dev.id.text !== selected.id.text || dev.name !== selected.name) {
      dev?.link.close();
      throw new Error("The device changed. Reconnect the pedal.");
    }
    if (resume) {
      if (!OUR_LOADER(dev.id)) { dev.link.close(); throw new Error("Unknown update loader"); }
      dev.link.close();
      if (!await updater.resume(build.image, build.product, progress)) throw new Error("Update loader disconnected");
    } else {
      await updater.installOn(dev, build.image, build.product, progress);
    }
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
// Only ordinary catalog versions participate in the default selection.
const publicVersions = Array.from(picker.options, option => option.value)
  .filter(version => /^\d+\.\d+\.\d+$/.test(version))
  .sort((a, b) => b.localeCompare(a, "en", { numeric: true }));
if (publicVersions.length) picker.value = publicVersions[0];
if (linkedVersion === "m3-gate-01") {
  picker.add(new Option("Experimental · Smart Gate · 48 kHz / DMA16", linkedVersion));
}
if (linkedVersion === "bench-perf-48000-64") {
  picker.add(new Option("0.2.2 · Bench only · 48 kHz / DMA64", linkedVersion));
}
if (Array.from(picker.options).some(option => option.value === linkedVersion)) picker.value = linkedVersion;
picker.onchange = loadManifest;
window.addEventListener("beforeunload", e => { if (writing) { e.preventDefault(); e.returnValue = ""; } });
drawSteps();
loadManifest();
