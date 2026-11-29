// SPDX-License-Identifier: GPL-3.0-only
import { randomBytes } from "node:crypto";
import { readFile } from "node:fs/promises";
import { resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { pack7, unpack7, Updater } from "../web/pxota.js";
import { nodeMidiAccess } from "./midi-node.mjs";

const errors = ["OK", "invalid LLFX format", "unsupported ABI or audio profile",
  "resource or entry bounds", "file CRC mismatch", "unexpected transaction or offset", "mode or load limit"];

async function exchange(link, header, data) {
  const body = [...header, ...data];
  const check = ~body.reduce((a, b) => a + b, 0) & 255;
  const frame = [0xf0, ...pack7([0, 0x59, 0x48, body.length & 255, body.length >> 8, 0, ...body, check]), 0xf7];
  for (let attempt = 0; attempt < 3; ++attempt) {
    if (!link.send(frame)) throw new Error("MIDI send failed");
    const deadline = Date.now() + 1200;
    while (Date.now() < deadline) {
      const reply = await link.read(deadline - Date.now());
      if (!reply) break;
      if (reply[0] !== 0xf0 || reply.at(-1) !== 0xf7) continue;
      const d = unpack7(reply.slice(1, -1));
      if (d.length !== 15 || d[0] || d[1] !== 0x59 || d[2] !== 0x49 || d[3] !== 8 || d[4] || d[5] ||
          !header.every((v, i) => v === d[6+i]) || (d.slice(6).reduce((a,b) => a+b, 0) & 255) !== 255) continue;
      if (d[13]) throw new Error(errors[d[13]] || "unknown pedal error");
      return;
    }
  }
  throw new Error("No LLFX acknowledgement. Check the M5 build ID and USB-MIDI connection.");
}

export async function upload(link, file, slot = 1, parallel = false) {
  if (file.length < 68 || file.length > 4096 || ![1, 2].includes(slot)) throw new Error("Invalid file size or slot");
  const token = [...randomBytes(4)];
  if (!token.some(Boolean)) token[0] = 1;
  const header = (op, n) => [op, ...token, n & 255, n >> 8];
  await exchange(link, header(1, file.length), [slot-1, Number(parallel)]);
  for (let pos = 0; pos < file.length; pos += 256)
    await exchange(link, header(2, pos), file.subarray(pos, pos+256));
  await exchange(link, header(3, file.length), []);
}

async function main(args) {
  const [file, slotText = "1", topology = "serial"] = args;
  if (!file || args.length > 3 || !["1","2"].includes(slotText) || !["serial","parallel"].includes(topology))
    throw new Error('Usage: node tools/load-llfx.mjs "Klon Drive.llfx" [1|2] [serial|parallel]');
  const bytes = await readFile(file);
  const midi = (await import("@julusian/midi")).default;
  const access = nodeMidiAccess(midi);
  try {
    const device = await new Updater(access).find(id => id.text === "BlackBox_970");
    if (!device) throw new Error("Running COMPUTE pedal not found on USB-MIDI");
    try {
      await upload(device.link, bytes, Number(slotText), topology === "parallel");
      console.log(`Loaded ${file} in RAM slot ${slotText} on ${device.name} (${topology}).`);
    } finally { device.link.close(); }
  } finally { access.close(); }
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url))
  main(process.argv.slice(2)).catch(error => { console.error(error.message); process.exitCode = 1; });
