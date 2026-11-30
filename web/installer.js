// SPDX-License-Identifier: GPL-3.0-only
// Adapted from the pinned browser installer. Connect and reconnect only identify the pedal.
import { Updater, NEW_LAYOUT, IS_OTA, matchingLoader, m6SourceOK } from "./pxota.js?v=m6-store-02";
import { loadBuild, installerChoices, latestPublicVersion } from "./catalog.js?v=m6-latency-01";

import { upload, installedEffects, removeEffect, activateEffect } from "./llfx.js?v=m6-store-02";
import { sha256hex } from "./pxpkg.js";

const latencyKentaurDigest = "1301ecd82f8428c85b37fe809d447424ff373e6f027b0bf636f1d1417dac017c";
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
let catalog = null;
let writing = false, probing = false, selection = 0;

function log(text) {
  $("log").textContent += "[" + new Date().toLocaleTimeString() + "] " + text + "\n";
  $("log").scrollTop = $("log").scrollHeight;
}
const hasStore = id => ["BlackBox_971", "BlackBox_972"].includes(id?.text);
function render() {
  const id = device?.id;
  const loader = id && IS_OTA(id);
  const blocked = id && NEW_LAYOUT(id);
  $("connect").disabled = writing || probing || !navigator.requestMIDIAccess;
  picker.disabled = writing;
  const persistent = hasStore(id);
  $("load-effect").disabled = writing || probing || !(persistent || id?.text === "BlackBox_970");
  $("persist-effect").disabled = writing || probing || !persistent;
  $("installed-effects").hidden = !persistent;
  $("effect-list").disabled = writing || probing || !catalog?.length;
  $("activate-effect").hidden = id?.text !== "BlackBox_972";
  $("activate-effect").disabled = writing || probing || !catalog?.length;
  $("remove-effect").disabled = writing || probing || !persistent || !catalog?.length;
  for (const control of ["effect-slot", "effect-route", "effect-file"]) $(control).disabled = writing;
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
  const latency = picker.value === "m6-latency-01";
  $("bundled-effect").href = latency ? "modules/m6-latency-01/KENTAUR.llfx" : "modules/m5-kentaur-01/KENTAUR.llfx";
  $("bundled-fold").href = latency ? "modules/m6-latency-01/SOFT-FOLD.llfx" : "modules/m6-store-02/SOFT-FOLD.llfx";
  $("mistress-file").hidden = !latency;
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
function showCatalog(entries) {
  catalog = entries;
  const list = $("effect-list");
  list.replaceChildren();
  for (const item of entries || []) {
    const label = item.damaged ? "Damaged effect " + item.id : item.name;
    list.add(new Option(label + " · v" + item.version, String(item.id)));
  }
  if (!entries?.length) list.add(new Option(entries ? "No installed effects" : "Catalog unavailable", ""));
}
async function selectedLink(selected) {
  const dev = await updater.find(id => id.text === selected.id.text);
  if (dev && dev.link.input.id === selected.inputId && dev.link.output.id === selected.outputId) return dev.link;
  dev?.link.close();
  device = null;
  $("state").textContent = "Check USB connection";
  throw new Error("Reconnect the selected pedal.");
}

async function connect() {
  if (probing || writing) return;
  probing = true;
  showCatalog(null);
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
    if (hasStore(device?.id)) {
      const link = await selectedLink(device);
      try { showCatalog(await installedEffects(link, device?.id.text === "BlackBox_972")); }
      catch (error) { $("effect-status").textContent = error.message; }
      finally { link.close(); }
    }
    log(device ? device.id.text + " · " + device.name : "No response" + updater.seen());
  } catch (error) {
    $("state").textContent = "MIDI error";
    $("msg").textContent = error.message;
  } finally {
    probing = false;
    render();
  }
}
async function effectAction(action) {
  if (writing || probing || !device) return;
  const persistent = action !== "ram";
  if (persistent && !hasStore(device.id)) return;
  const selected = device;
  const file = $("effect-file").files[0];
  const slot = Number($("effect-slot").value);
  const parallel = $("effect-route").value === "parallel";
  const entry = catalog?.find(item => String(item.id) === $("effect-list").value);
  const status = $("effect-status");
  let link;
  writing = true;
  render();
  try {
    link = await selectedLink(selected);
    if (action === "activate") {
      if (!entry) throw new Error("Select an installed effect.");
      await activateEffect(link, entry, slot, parallel);
      status.textContent = entry.name + " loaded in slot " + slot + ".";
      return;
    }
    if (action === "remove") {
      if (!entry) throw new Error("Select an installed effect.");
      await removeEffect(link, entry);
      status.textContent = "Effect removed.";
      return;
    }
    let bytes;
    if (file) {
      const limit = selected.id.text === "BlackBox_972" ? 65534 : 4096;
      if (file.size < 68 || file.size > limit) throw new Error("This pedal accepts LLFX files from 68 to " + limit + " bytes.");
      bytes = new Uint8Array(await file.arrayBuffer());
    } else {
      status.textContent = "Checking KENTAUR.llfx…";
      const response = await fetch($("bundled-effect").href);
      if (!response.ok) throw new Error("Could not download KENTAUR.llfx.");
      bytes = new Uint8Array(await response.arrayBuffer());
      if (await sha256hex(bytes) !== (picker.value === "m6-latency-01" ? latencyKentaurDigest : kentaurDigest)) throw new Error("KENTAUR.llfx failed SHA-256 verification.");
    }
    status.textContent = persistent ? "Installing effect…" : "Loading into slot " + slot + "…";
    await upload(link, bytes, slot, parallel, persistent);
    status.textContent = (file?.name || "KENTAUR.llfx") +
      (persistent ? " installed on the pedal." : " loaded in slot " + slot + ".");
  } catch (error) {
    status.textContent = "Load stopped. " + error.message;
  } finally {
    if (persistent) {
      showCatalog(null);
      if (link && !link.lost) {
        try { showCatalog(await installedEffects(link, device?.id.text === "BlackBox_972")); }
        catch (error) { status.textContent += " Catalog unavailable. " + error.message; }
      }
    }
    if (link?.lost) {
      device = null;
      $("state").textContent = "Check USB connection";
    }
    link?.close();
    log(status.textContent);
    writing = false;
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
$("load-effect").onclick = () => effectAction("ram");
$("persist-effect").onclick = () => effectAction("install");
$("activate-effect").onclick = () => effectAction("activate");
$("remove-effect").onclick = () => effectAction("remove");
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
