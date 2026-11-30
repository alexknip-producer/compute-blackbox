// SPDX-License-Identifier: GPL-3.0-only
import { pack7, unpack7 } from "./pxota.js?v=m6-store-02";

const errors = ["OK", "invalid LLFX format", "unsupported ABI or audio profile",
  "resource or entry bounds", "file CRC mismatch", "unexpected transaction or offset", "mode or load limit",
  "effect storage is full", "effect storage I/O error", "damaged installed effect"];

async function exchange(link, header, data) {
  const body = [...header, ...data];
  const check = ~body.reduce((a, b) => a + b, 0) & 255;
  const frame = [0xf0, ...pack7([0, 0x59, 0x48, body.length & 255, body.length >> 8, 0, ...body, check]), 0xf7];
  for (let attempt = 0; attempt < 3; ++attempt) {
    if (!link.send(frame)) throw new Error("MIDI send failed");
    const deadline = Date.now() + (header[0] === 4 ? 20000 : [6,7].includes(header[0]) ? 5000 : 1200);
    while (Date.now() < deadline) {
      const reply = await link.read(deadline - Date.now());
      if (!reply) break;
      if (reply[0] !== 0xf0 || reply.at(-1) !== 0xf7) continue;
      const d = unpack7(reply.slice(1, -1));
      if (d.length < 15 || d.length !== 7+d[3] || d[0] || d[1] !== 0x59 || d[2] !== 0x49 || (header[0] !== 5 && d[3] !== 8) || d[4] || d[5] ||
          !header.every((v, i) => v === d[6+i]) || (d.slice(6).reduce((a,b) => a+b, 0) & 255) !== 255) continue;
      if (d[13]) throw new Error(errors[d[13]] || "unknown pedal error");
      return Uint8Array.from(d.slice(14, -1));
    }
  }
  throw new Error("No LLFX acknowledgement. Check the firmware build ID and USB-MIDI connection.");
}

function transaction() {
  const token = crypto.getRandomValues(new Uint8Array(4));
  if (!token.some(Boolean)) token[0] = 1;
  return (op, n) => [op, ...token, n & 255, n >> 8];
}

export async function upload(link, file, slot = 1, parallel = false, persistent = false) {
  if (file.length < 68 || file.length > 65534 || ![1, 2].includes(slot)) throw new Error("Invalid file size or slot");
  const header = transaction();
  await exchange(link, header(1, file.length), [slot-1, Number(parallel)]);
  for (let pos = 0; pos < file.length; pos += 256)
    await exchange(link, header(2, pos), file.subarray(pos, pos+256));
  await exchange(link, header(persistent ? 4 : 3, file.length), []);
}

export async function installedEffects(link, paged = true) {
  const entries = [];
  const header = transaction();
  do {
    const bytes = await exchange(link, header(5, entries.length), []);
    if (bytes.length % 33 || bytes.length > 132) throw new Error("Invalid pedal catalog");
    const view = new DataView(bytes.buffer);
    for (let i = 0; i < bytes.length; i += 33) {
      const name = new TextDecoder().decode(bytes.subarray(i+13, i+33)).split("\0")[0];
      entries.push({id: view.getUint32(i, true), version: view.getUint32(i+4, true),
        generation: view.getUint32(i+8, true), name, damaged: !!bytes[i+12]});
    }
    if (!paged || bytes.length < 132) return entries;
  } while (entries.length <= 78);
  throw new Error("Invalid pedal catalog size");
}

function entryKey(entry) {
  const bytes = new Uint8Array(8);
  const view = new DataView(bytes.buffer);
  view.setUint32(0, entry.id, true);
  view.setUint32(4, entry.generation, true);
  return bytes;
}

export async function removeEffect(link, entry) {
  await exchange(link, transaction()(6, 0), entryKey(entry));
}

export async function activateEffect(link, entry, slot = 1, parallel = false) {
  await exchange(link, transaction()(7, 0), [...entryKey(entry), slot-1, Number(parallel)]);
}
