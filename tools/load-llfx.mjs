// SPDX-License-Identifier: GPL-3.0-only
import { readFile } from "node:fs/promises";
import { resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { Updater } from "../web/pxota.js";
import { upload, uploadImpulse } from "../web/llfx.js";
export { upload };
import { nodeMidiAccess } from "./midi-node.mjs";

async function main(args) {
  const [file, slotText = "1", topology = "serial"] = args;
  if (!file || args.length > 3 || !/^([1-9]|1[0-6])$/.test(slotText) || !["serial","parallel"].includes(topology))
    throw new Error('Usage: node tools/load-llfx.mjs "KENTAUR.llfx" [slot 1..16] [serial|parallel] or node tools/load-llfx.mjs "Atlanta.llir"');
  const bytes = await readFile(file);
  const impulse = bytes.subarray(0, 4).toString("ascii") === "LIR1";
  if (impulse && args.length !== 1)
    throw new Error("LIR1 uses the library slot chosen during WAV import. Pass only the .llir filename.");
  const midi = (await import("@julusian/midi")).default;
  const access = nodeMidiAccess(midi);
  try {
    const device = await new Updater(access).find(id => ["BlackBox_970", "BlackBox_971", "BlackBox_972"].includes(id.text));
    if (!device) throw new Error("Running COMPUTE pedal not found on USB-MIDI");
    try {
      if (impulse) {
        await uploadImpulse(device.link, bytes);
        console.log(`Installed ${file} in IR slot ${bytes.readUInt16LE(6)} on ${device.name}.`);
        return;
      }
      await upload(device.link, bytes, Number(slotText), topology === "parallel");
      console.log(`Loaded ${file} in RAM slot ${slotText} on ${device.name} (${topology}).`);
    } finally { device.link.close(); }
  } finally { access.close(); }
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url))
  main(process.argv.slice(2)).catch(error => { console.error(error.message); process.exitCode = 1; });
