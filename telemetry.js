// SPDX-License-Identifier: GPL-3.0-only
const endpoint = "https://compute-telemetry.kraftknip-dde.workers.dev/event";
const preference = "compute.installation-statistics";

function enabled() {
  try { return localStorage.getItem(preference) !== "off"; }
  catch { return false; }
}

export function bindTelemetryPreference(checkbox) {
  if (!checkbox) return;
  const sync = () => { checkbox.checked = enabled(); };
  sync();
  checkbox.onchange = () => {
    try { localStorage.setItem(preference, checkbox.checked ? "on" : "off"); }
    catch { /* Storage can be unavailable in private or embedded contexts. */ }
    sync();
  };
  window.addEventListener("storage", event => { if (!event.key || event.key === preference) sync(); });
}

async function send(body, attempt = 0) {
  if (!enabled()) return;
  try {
    const response = await fetch(endpoint, {
      method: "POST",
      headers: {"Content-Type": "application/json"},
      body,
      credentials: "omit",
      referrerPolicy: "no-referrer",
      keepalive: true,
      signal: AbortSignal.timeout(4000)
    });
    if (response.status < 500 && response.status !== 429) return;
  } catch { /* Retry a transient network failure with the original event ID. */ }
  if (attempt < 2) setTimeout(() => send(body, attempt + 1), 1000 * (attempt + 1));
}

function record(type, version, module) {
  if (!enabled()) return;
  try {
    const body = JSON.stringify({id: crypto.randomUUID(), type, version: String(version), module});
    setTimeout(() => send(body), 0);
  } catch { /* Statistics never affect the installation. */ }
}

export function firmwareInstalled(version) {
  if (version) record("firmware_install", version, null);
}

export function moduleInstalled(file, installed = []) {
  if (!enabled() || file.length < 64 || file[0] !== 76 || file[1] !== 76 || file[2] !== 70 || file[3] !== 88) return;
  const header = new DataView(file.buffer, file.byteOffset, file.byteLength);
  const id = header.getUint32(12, true);
  // User NAM captures have content-derived IDs and are stored as LLFX containers.
  const userNam = ((id >>> 28) === 3 || (id >>> 31) === 1) &&
    file[40] === 78 && file[41] === 65 && file[42] === 77 && file[43] === 32;
  if (userNam) return;
  const type = installed.some(entry => entry.id === id) ? "llfx_update" : "llfx_install";
  record(type, header.getUint32(16, true), "0x" + id.toString(16).padStart(8, "0"));
}
