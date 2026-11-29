// SPDX-License-Identifier: GPL-3.0-only
// Adapted from the pinned browser installer. Connect and reconnect only identify the pedal.
import { Updater, NEW_LAYOUT, IS_OTA, OUR_LOADER } from "./pxota.js?v=port-identity-01";
import { loadBuild, installerChoices, latestPublicVersion } from "./catalog.js?v=m5-kentaur-01";

import { upload } from "./llfx.js";
import { sha256hex } from "./pxpkg.js";

const kentaurDigest = "e5477db314277d11559a41faacfbbe838d3d4b69a2626a2af543699c935daec9";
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
  $("load-effect").disabled = writing || probing || id?.text !== "BlackBox_970";
  for (const control of ["effect-slot", "effect-route", "effect-file"]) $(control).disabled = writing;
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
  $("effect-status").textContent = "";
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
          $("effect-status").textContent = "";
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
async function loadEffect() {
  if (writing || probing || device?.id.text !== "BlackBox_970") return;
  const selected = device;
  const file = $("effect-file").files[0];
  const slot = Number($("effect-slot").value);
  const parallel = $("effect-route").value === "parallel";
  const status = $("effect-status");
  let dev;
  writing = true;
  render();
  try {
    let bytes;
    if (file) {
      if (file.size < 68 || file.size > 4096) throw new Error("M5 accepts LLFX files from 68 to 4096 bytes.");
      bytes = new Uint8Array(await file.arrayBuffer());
    } else {
      status.textContent = "Checking KENTAUR.llfx…";
      const response = await fetch($("bundled-effect").href);
      if (!response.ok) throw new Error("Could not download KENTAUR.llfx.");
      bytes = new Uint8Array(await response.arrayBuffer());
      if (await sha256hex(bytes) !== kentaurDigest) throw new Error("KENTAUR.llfx failed SHA-256 verification.");
    }
    status.textContent = "Connecting to the pedal…";
    dev = await updater.find(id => id.text === selected.id.text);
    if (!dev || dev.link.input.id !== selected.inputId || dev.link.output.id !== selected.outputId) {
      device = null;
      $("state").textContent = "Check USB connection";
      throw new Error("Reconnect the selected pedal.");
    }
    status.textContent = "Loading into slot " + slot + "…";
    await upload(dev.link, bytes, slot, parallel);
    status.textContent = (file?.name || "KENTAUR.llfx") + " loaded in slot " + slot + ".";
  } catch (error) {
    status.textContent = "Load stopped. " + error.message;
  } finally {
    if (dev?.link.lost) {
      device = null;
      $("state").textContent = "Check USB connection";
    }
    dev?.link.close();
    log(status.textContent);
    writing = false;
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
$("load-effect").onclick = loadEffect;
$("install").onclick = () => install(false);
$("resume").onclick = () => install(true);
const linkedVersion = new URLSearchParams(window.location.search).get("version");
const choices = installerChoices(linkedVersion);
for (const { version, title } of choices) picker.add(new Option(title, version));
picker.value = choices.some(build => build.version === linkedVersion) ? linkedVersion : latestPublicVersion();
picker.onchange = loadManifest;
window.addEventListener("beforeunload", e => { if (writing) { e.preventDefault(); e.returnValue = ""; } });
drawSteps();
loadManifest();
