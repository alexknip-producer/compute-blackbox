import { upload, uploadSerial, clearSlot, effectCapabilities, installedEffects, removeEffect, activateEffect } from "./llfx.js?v=m8-ui-03";
import { startEditor } from "./editor.js?v=llfx-library-01";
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
import {pedalSession,usePedal} from "./pedal-session.js";
let device, catalog, probing=false, writing=false;

const session=pedalSession(()=>{},()=>{
  if (writing || probing) return;
  device=null; $("state").textContent="Check USB connection"; render();
});
async function selectedLink(selected) {
  try { return await session.selectedLink(selected); }
  catch(error) {
    device=null; $("state").textContent="Check USB connection"; render();
    throw error;
  }
}
const editor=startEditor(selectedLink);
const hasStore=id=>["BlackBox_971","BlackBox_972"].includes(id?.text);
const latencyBuild=()=>device?.slots>=3;
function render(){
  editor.update(device,writing || probing);
  const id=device?.id;
  $("connect").disabled=writing || probing || !navigator.requestMIDIAccess;
  $("devinfo").hidden=!id;
  if (id) {
    $("d-model").textContent=id.model;
    $("d-port").textContent=device.name;
    $("d-fw").textContent=id.text;
  }
  $("quick-loader").hidden=!device || !!device.editor;
  const latency=latencyBuild();
  $("bundled-effect").href=latency ? chainModules[0][0] : "modules/m5-kentaur-01/KENTAUR.llfx";
  $("mistress-file").hidden=!latency;
  $("bundled-fold").href=latency ? "modules/m6-latency-01/SOFT-FOLD.llfx" : "modules/m6-store-02/SOFT-FOLD.llfx";
  const persistent = hasStore(id);
  const slots = device?.slots || 2;
  $("delay-file").hidden = slots < 3;
  $("delay-file").href = device?.wet ? wetDelay[0] : syncDelay[0];
  const selector = $("effect-slot");
  if (selector.options.length !== slots) {
    const keep = Number(selector.value) || 1;
    selector.replaceChildren(...Array.from({length: slots}, (_, i) => new Option(String(i+1), String(i+1))));
    selector.value = String(Math.min(keep, slots));
  }
  $("clear-slot").hidden = slots < 3;
  $("clear-slot").disabled = writing || probing || slots < 3;
  $("load-chain").disabled = writing || probing || slots < 3;
  $("load-chain").hidden = slots < 3;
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
    const updater=await session.open();
    await usePedal(async()=>{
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
    });
  } catch (error) {
    $("state").textContent = error.message;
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
    await usePedal(async()=>{
      try {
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
          if (await sha256hex(bytes) !== (latencyBuild() ? latencyKentaurDigest : kentaurDigest)) throw new Error("KENTAUR.llfx failed SHA-256 verification.");
        }
        status.textContent = persistent ? "Installing effect…" : "Loading into slot " + slot + "…";
        await upload(link, bytes, slot, parallel, persistent);
        status.textContent = (file?.name || "KENTAUR.llfx") +
          (persistent ? " installed on the pedal." : " loaded in slot " + slot + ".");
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
      }
    });
  } catch (error) {
    status.textContent = "Load stopped. " + error.message;
  } finally {
    writing = false;
    render();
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

for (const name of ["sound","library"]) $("tab-"+name).onclick=()=>{
  $("live-editor").hidden=name!=="sound";
  $("module-library").hidden=name!=="library";
  for (const tab of ["sound","library"]) $("tab-"+tab).setAttribute("aria-pressed",String(tab===name));
};
if (location.hash==="#library") $("tab-library").click();
window.addEventListener("beforeunload",e=>{ if(writing){e.preventDefault();e.returnValue="";} });
render();
