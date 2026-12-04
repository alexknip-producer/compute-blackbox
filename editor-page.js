import { orderedModules } from "./module-library.js?v=m12-headroom-01";
import { bluetoothDiagnostic, upload, uploadSerial, clearSlot, effectCapabilities, installedEffects, removeEffect, activateEffect } from "./llfx.js?v=m12-headroom-01";
import {formatBluetoothReport} from "./bluetooth-report.js?v=m9-ble-editor-03";
import {startCopilot} from "./copilot.js?v=m9-ble-editor-02";
import { startEditor } from "./editor.js?v=m12-headroom-01";
import { sha256hex } from "./pxpkg.js";

const latencyKentaurDigest = "4dc87aeeca29c6a98adcde599c558dc2304ad93f82b5be422dd431f409843825";
const chainModules = [
  ["firmware/m12-universal-01/quick-loader/KENTAUR.llfx", latencyKentaurDigest],
  ["firmware/m12-universal-01/quick-loader/MISTRESS.llfx", "63b0c21c905f81f3946306654af3832ba0ff2ff976da6e6426f90c052e4e249e"],
];
const tempoDelay = ["firmware/m12-universal-01/quick-loader/DIGITAL-DELAY-TEMPO.llfx", "9c7d31e27f63eef6e97709a9ccb52be4f3ef38516351487dae31f972c4b81d47"];
// The quick loader also serves earlier firmware whose LLFX loader accepts profiles 1/2.
const previousMistress=["firmware/m8-cab-02/quick-loader/MISTRESS.llfx","f73050862cc4e86ad805fe5a27e364ebcb6f4a097efde365a893c76a2a8b16b1"];
const previousDelay=["firmware/m8-cab-02/quick-loader/DIGITAL-DELAY-TEMPO.llfx","48c3bd0fe3a7bca7c43fba649eb0c554eb7d515fe14b0f953a0f13ed9079fa36"];
const supportsTempoDelay=d=>d?.wet && d.extended && d.hostControls && d.levels && d.tails;
const $ = id => document.getElementById(id);
import {pedalSession,usePedal} from "./pedal-session.js?v=m9-ble-editor-01";
let device, catalog, copilot, stage=false, probing=false, writing=false;

import {connectBluetooth,bluetoothHelp} from "./bluetooth-editor.js?v=m9-cab-recording-01";
let wireless=null, reconnectPedal=null;
function releaseWireless() {
  const prior=wireless;
  wireless=null;
  prior?.disconnect();
}
function connectedLink(selected) {
  if (selected.transport==="Bluetooth") {
    if (selected!==wireless?.device || wireless.link.lost) throw new Error("Disconnected — Reconnect");
    return wireless.link;
  }
  return session.connectedLink(selected);
}
const session=pedalSession(()=>{},port=>{
  if (device?.transport==="Bluetooth") return;
  if (device && port.id && port.id!==device.inputId && port.id!==device.outputId) return;
  if (writing || probing) return;
  device=null; $("state").textContent=stage ? "USB disconnected · reconnect" : "Check USB connection"; render();
});
async function selectedLink(selected) {
  if (selected.transport==="Bluetooth") return connectedLink(selected);
  try { return await session.selectedLink(selected); }
  catch(error) {
    device=null; $("state").textContent="Check USB connection"; render();
    throw error;
  }
}
let editor;
const hasStore=id=>["BlackBox_971","BlackBox_972"].includes(id?.text);
const latencyBuild=()=>device?.slots>=3;
function stageText(selected,label) {
  if (selected && (device!==selected || selected.transport!=="Bluetooth")) return;
  $("state").textContent=label+(selected ? " · Bluetooth · "+selected.name : "");
  copilot?.update(stage,device,probing || writing,$("state").textContent);
}
function render(){
  if (!stage && !editor) editor=startEditor(selectedLink,stageText);
  editor?.update(stage ? null : device,writing || probing);
  copilot?.update(stage,device,writing || probing,$("state").textContent);
  const id=device?.id;
  const reconnect=$("state").textContent.includes("Reconnect");
  $("connect").textContent=$("cp-connect").textContent=reconnect ? "Reconnect" : "Connect";
  $("cp-connect-pedal").textContent=reconnect ? "Reconnect pedal" : "Connect pedal";
  $("connect").disabled=writing || probing;
  $("transport").disabled=$("cp-transport").disabled=writing || probing;
  $("usb-note").hidden=device?.transport!=="Bluetooth";
  $("read-bt").disabled=writing || probing || !device || device.transport==="Bluetooth";
  $("copy-bt").disabled=!$("bt-report").textContent;
  $("devinfo").hidden=!id;
  if (id) {
    $("d-model").textContent=id.model;
    $("d-port").textContent=device.name;
    $("d-fw").textContent=id.text;
  }
  $("quick-loader").hidden=!device || !!device.editor;
  const latency=latencyBuild();
  const canLoad=latency || !!$("effect-file").files?.length;
  $("bundled-effect").hidden=$("mistress-file").hidden=!latency;
  $("legacy-file-note").hidden=latency;
  const persistent = hasStore(id);
  const slots = device?.slots || 2;
  const includeDelay=supportsTempoDelay(device);
  $("mistress-file").href=(device?.nativeClock ? chainModules[1] : previousMistress)[0];
  $("delay-file").href=(device?.nativeClock ? tempoDelay : previousDelay)[0];
  $("delay-file").hidden=!includeDelay;
  $("load-chain").textContent=includeDelay ? "Load KENTAUR → MISTRESS → DIGITAL DELAY to RAM" : "Load KENTAUR → MISTRESS to RAM";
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
  $("load-effect").disabled = writing || probing || !canLoad || !(persistent || id?.text === "BlackBox_970");
  $("persist-effect").disabled = writing || probing || !canLoad || !persistent;
  $("installed-effects").hidden = !persistent;
  $("effect-list").disabled = writing || probing || !catalog?.length;
  $("activate-effect").hidden = id?.text !== "BlackBox_972";
  $("activate-effect").disabled = writing || probing || !catalog?.length;
  $("remove-effect").disabled = writing || probing || !persistent || !catalog?.length;
  for (const control of ["effect-slot", "effect-route", "effect-file"]) $(control).disabled = writing;
  $("effect-route").disabled = writing || Number(selector.value) > 2;
}
function showCatalog(entries) {
  catalog = entries && orderedModules(entries);
  const list = $("effect-list");
  list.replaceChildren();
  for (const item of catalog || []) {
    const label = item.damaged ? "Damaged effect " + item.id : item.name;
    const parts=[item.category==="Other" ? "" : item.category, label, "v"+item.version];
    list.add(new Option(parts.filter(Boolean).join(" · "), String(item.id)));
  }
  if (!entries?.length) list.add(new Option(entries ? "No installed effects" : "Catalog unavailable", ""));
}
async function connect() {
  if (probing || writing) return;
  probing = true;
  $("bt-report").textContent="";
  $("bt-message").textContent="";
  showCatalog(null);
  $("effect-status").textContent = "";
  releaseWireless();
  device = null;
  $("state").textContent = "Searching…";
  render();
  try {
    const bluetooth=$("transport").value==="Bluetooth";
    // Invoke the chooser in the original click event, before waiting for locks.
    if (bluetooth) wireless=await connectBluetooth(pedal=>{
      if (wireless?.device.inputId!==pedal.id) return;
      reconnectPedal=pedal;
      wireless=device=null;
      $("state").textContent="Disconnected — Reconnect";
      render();
    },label=>stageText(null,label),reconnectPedal);
    else if (!navigator.requestMIDIAccess) throw new Error("USB MIDI requires Chrome or Edge with MIDI access.");
    if (bluetooth) reconnectPedal=null;
    await editor?.idle();
    const updater=bluetooth ? null : await session.open();
    await usePedal(async()=>{
      if (bluetooth && !wireless) throw new Error("Disconnected — Reconnect");
      device = bluetooth ? wireless.device : await updater.identify();
      if (device && !bluetooth) device.transport="USB";
      $("state").textContent = device ? (bluetooth ? "Synchronizing · Bluetooth · "+device.name : device.transport+" connected") : "Pedal not found";
      if (hasStore(device?.id)) {
        const link = await selectedLink(device);
        try {
          if (device.id.text === "BlackBox_972") Object.assign(device, await effectCapabilities(link));
          if (!device.editor && (!stage || !device.copilot)) showCatalog(await installedEffects(link, device.id.text === "BlackBox_972"));
        }
        catch (error) { if (bluetooth) throw new Error("Synchronizing — "+error.name+" · "+error.message); $("effect-status").textContent = error.message; }
        finally { link.close(); }
      }
    });
  } catch (error) {
    releaseWireless();
    device=null;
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
    await editor?.idle();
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
          const includeDelay=supportsTempoDelay(selected);
          const chain=[chainModules[0],selected.nativeClock ? chainModules[1] : previousMistress];
          if (includeDelay) chain.push(selected.nativeClock ? tempoDelay : previousDelay);
          status.textContent = "Verifying serial chain…";
          const files = await Promise.all(chain.map(async ([path, digest]) => {
            const response = await fetch(path);
            if (!response.ok) throw new Error("Could not download " + path);
            const bytes = new Uint8Array(await response.arrayBuffer());
            if (await sha256hex(bytes) !== digest) throw new Error(path + " failed SHA-256 verification.");
            return bytes;
          }));
          status.textContent = "Loading serial chain to RAM…";
          await uploadSerial(link, files);
          status.textContent = includeDelay ? "Active in RAM: KENTAUR → MISTRESS → DIGITAL DELAY." : "Active in RAM: KENTAUR → MISTRESS.";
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
          if (!latencyBuild()) throw new Error("Select a local LLFX compatible with this firmware.");
          status.textContent = "Checking KENTAUR.llfx…";
          const response = await fetch($("bundled-effect").href);
          if (!response.ok) throw new Error("Could not download KENTAUR.llfx.");
          bytes = new Uint8Array(await response.arrayBuffer());
          if (await sha256hex(bytes) !== latencyKentaurDigest) throw new Error("KENTAUR.llfx failed SHA-256 verification.");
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
$("read-bt").onclick = async () => {
  if (!device || probing || writing) return;
  const selected=device;
  const scope=$("diag-scope").value;
  writing=true;
  $("bt-report").textContent="";
  $("bt-message").textContent="Reading…";
  render();
  try {
    await editor?.idle();
    await usePedal(async () => {
      const link=await selectedLink(selected);
      try {
        const diagnostic=await bluetoothDiagnostic(link,scope);
        $("bt-report").textContent=formatBluetoothReport(diagnostic, selected, scope);
        $("bt-message").textContent="Report ready.";
      } finally {
        if (link.lost) {
          device=null;
          $("state").textContent="Check USB connection";
        }
        link.close();
      }
    });
  } catch (error) {
    $("bt-message").textContent=error.message;
  } finally {
    writing=false;
    render();
  }
};
$("copy-bt").onclick = async () => {
  try {
    await navigator.clipboard.writeText($("bt-report").textContent);
    $("bt-message").textContent="Report copied.";
  } catch {
    const range=document.createRange();
    range.selectNodeContents($("bt-report"));
    const selection=window.getSelection();
    selection.removeAllRanges();
    selection.addRange(range);
    $("bt-message").textContent="Report selected. Use your browser’s Copy command.";
  }
};
function selectTransport(value) {
  $("transport").value=$("cp-transport").value=value;
  $("nomidi").hidden=value==="Bluetooth" ? !!navigator.bluetooth : !!navigator.requestMIDIAccess;
  $("transport-help").textContent=value==="Bluetooth" ? bluetoothHelp : "USB MIDI requires Chrome or Edge with MIDI access.";
  if (!device) $("state").textContent=$("nomidi").hidden ? "Waiting for "+value : $("transport-help").textContent;
  render();
}
for (const selector of [$("transport"),$("cp-transport")]) selector.onchange=()=>{
  releaseWireless();
  device=null;
  reconnectPedal=null;
  selectTransport(selector.value);
};
$("connect").onclick = connect;
$("effect-slot").onchange = render;
$("effect-file").onchange = render;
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
function route() {
  const open=location.hash==="#copilot";
  if (open!==stage) {
    stage=open;
    if (device?.transport==="Bluetooth") $("state").textContent="Synchronizing · Bluetooth · "+device.name;
    if (!copilot) copilot=startCopilot({connect,onStage:stageText,openLink:connectedLink,
      disconnect:message=>{releaseWireless();device=null;$("state").textContent=message;render();}});
    document.body.classList.toggle("cp-open",open);
    $("editor-view").hidden=open;
    $("copilot").hidden=!open;
    document.title=open ? "COMPUTE — Copilot" : "COMPUTE — LLFX Preset Editor";
    render();
  }
  if (location.hash==="#library") $("tab-library").click();
  if (location.hash==="#sound") $("tab-sound").click();
}
window.addEventListener("hashchange",route);
route();
selectTransport(!navigator.requestMIDIAccess && navigator.bluetooth ? "Bluetooth" : "USB");
window.addEventListener("pagehide",()=>{
  if (!wireless) return;
  releaseWireless();
  device=null;
  $("state").textContent="Disconnected — Reconnect";
  render();
});
window.addEventListener("beforeunload",e=>{ if(writing){e.preventDefault();e.returnValue="";} });
render();
