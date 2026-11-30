// SPDX-License-Identifier: GPL-3.0-only
// Adapted from the pinned browser installer. Connect and reconnect only identify the pedal.
import { Updater, NEW_LAYOUT, IS_OTA, matchingLoader, m6SourceOK } from "./pxota.js?v=m6-store-02";
import { loadBuild, installerChoices, latestPublicVersion } from "./catalog.js?v=m8-cab-01";

import { upload, uploadSerial, clearSlot, effectCapabilities, installedEffects, removeEffect, activateEffect } from "./llfx.js?v=m8-cab-01";
import { startEditor } from "./editor.js?v=m8-cab-01";
import { sha256hex } from "./pxpkg.js";

const latencyKentaurDigest = "1301ecd82f8428c85b37fe809d447424ff373e6f027b0bf636f1d1417dac017c";
const chainModules = [
  ["modules/m6-latency-01/KENTAUR.llfx", latencyKentaurDigest],
  ["modules/m6-latency-01/MISTRESS.llfx", "1a58ecd92941d56209b6bc63e6def029b0bbaf2d917b5c00778ddeae1ec7f9dd"],
];
const syncDelay = ["modules/m6-chain-01/DIGITAL-DELAY.llfx", "48ad673c583ef4667bc6e8f3472049adc09dea478cd531a51bdfc01f64e5b848"];
const wetDelay = ["modules/m6-wet-01/DIGITAL-DELAY.llfx", "904574b5a2f049ae08c6200acd901105c53a2e9f409f15dcc6c39f4d8dc02885"];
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

const editor=startEditor(selectedLink);

function log(text) {
  $("log").textContent += "[" + new Date().toLocaleTimeString() + "] " + text + "\n";
  $("log").scrollTop = $("log").scrollHeight;
}
const hasStore = id => ["BlackBox_971", "BlackBox_972"].includes(id?.text);
const wetBuild = version => ["m6-wet-01", "m6-wet-02", "m6-usb-01", "m7-presets-01", "m7-presets-02", "m7-presets-03", "m8-ui-01", "m8-ui-02","m8-cab-01"].includes(version);
const chainBuild = version => version === "m6-chain-01" || wetBuild(version);
const latencyBuild = version => version === "m6-latency-01" || chainBuild(version);
function render() {
  editor.update(device,writing || probing);
  const id = device?.id;
  const loader = id && IS_OTA(id);
  const blocked = id && NEW_LAYOUT(id);
  $("connect").disabled = writing || probing || !navigator.requestMIDIAccess;
  picker.disabled = writing;
  $("quick-loader").hidden = device ? !!device.editor : ["m8-ui-01","m8-ui-02","m8-cab-01"].includes(picker.value);
  const persistent = hasStore(id);
  const slots = device?.slots || 2;
  $("delay-file").hidden = !chainBuild(picker.value) && slots < 3;
  $("delay-file").href = (device ? device.wet : wetBuild(picker.value)) ? wetDelay[0] : syncDelay[0];
  const selector = $("effect-slot");
  if (selector.options.length !== slots) {
    const keep = Number(selector.value) || 1;
    selector.replaceChildren(...Array.from({length: slots}, (_, i) => new Option(String(i+1), String(i+1))));
    selector.value = String(Math.min(keep, slots));
  }
  $("clear-slot").hidden = slots < 3;
  $("clear-slot").disabled = writing || probing || slots < 3;
  $("load-chain").disabled = writing || probing || slots < 3;
  $("load-chain").hidden = slots < 3 && !chainBuild(picker.value);
  if (Number(selector.value) > 2) $("effect-route").value = "serial";
  $("load-effect").disabled = writing || probing || !(persistent || id?.text === "BlackBox_970");
  $("persist-effect").disabled = writing || probing || !persistent;
  $("installed-effects").hidden = !persistent;
  $("effect-list").disabled = writing || probing || !catalog?.length;
  $("activate-effect").hidden = id?.text !== "BlackBox_972";
  $("activate-effect").disabled = writing || probing || !catalog?.length;
  $("remove-effect").disabled = writing || probing || !persistent || !catalog?.length;
  for (const control of ["effect-slot", "effect-route", "effect-file"]) $(control).disabled = writing;
  $("effect-route").disabled = writing || Number(selector.value) > 2;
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
  const latency = latencyBuild(picker.value);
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
  render();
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
    await editor.idle();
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
      try {
        if (device.id.text === "BlackBox_972") Object.assign(device, await effectCapabilities(link));
        showCatalog(await installedEffects(link, device.id.text === "BlackBox_972"));
      }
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
  const persistent = ["install", "activate", "remove"].includes(action);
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
    await editor.idle();
    link = await selectedLink(selected);
    if (action === "clear") {
      await clearSlot(link, slot);
      status.textContent = "RAM slot " + slot + " cleared.";
      return;
    }
    if (action === "chain") {
      if (!(selected.slots >= 3)) throw new Error("Install the experimental serial-chain firmware first.");
      status.textContent = "Verifying KENTAUR, MISTRESS and DIGITAL DELAY…";
      const files = await Promise.all([...chainModules, selected.wet ? wetDelay : syncDelay].map(async ([path, digest]) => {
        const response = await fetch(path);
        if (!response.ok) throw new Error("Could not download " + path);
        const bytes = new Uint8Array(await response.arrayBuffer());
        if (await sha256hex(bytes) !== digest) throw new Error(path + " failed SHA-256 verification.");
        return bytes;
      }));
      status.textContent = "Loading serial chain to RAM…";
      await uploadSerial(link, files);
      status.textContent = "Active in RAM: KENTAUR → MISTRESS → DIGITAL DELAY.";
      return;
    }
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
      if (await sha256hex(bytes) !== (latencyBuild(picker.value) ? latencyKentaurDigest : kentaurDigest)) throw new Error("KENTAUR.llfx failed SHA-256 verification.");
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
    await editor.idle();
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
$("effect-slot").onchange = render;
$("clear-slot").onclick = () => effectAction("clear");
$("load-chain").onclick = () => effectAction("chain");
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
