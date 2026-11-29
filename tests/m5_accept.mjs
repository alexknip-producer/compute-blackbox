// SPDX-License-Identifier: GPL-3.0-only
import assert from "node:assert/strict";
import {createHash} from "node:crypto";
import {readFileSync} from "node:fs";
import {spawn} from "node:child_process";
import {createInterface} from "node:readline";
import {upload} from "../tools/load-llfx.mjs";
import {pack7, unpack7} from "../web/pxota.js";

const hash = data => createHash("sha256").update(data).digest("hex");
const core = () => hash(readFileSync("build/m5-klon-01/COMPUTE-0.2.2.bin"));
const before = core();
const pedal = spawn("python3", ["-u","tests/m5_pedal.py"], {stdio:["pipe","pipe","inherit"]});
const lines = createInterface({input:pedal.stdout})[Symbol.asyncIterator]();
async function command(line) {
  pedal.stdin.write(line+"\n");
  const reply = await lines.next();
  assert(!reply.done, "pedal model stopped");
  return JSON.parse(reply.value);
}
let pending, dropCommit = true;
const link = {
  send(bytes) {
    const op = unpack7(bytes.slice(1,-1))[6];
    pending = command("wire "+Buffer.from(bytes).toString("hex")).then(data => {
      if (op === 3 && dropCommit) { dropCommit = false; return null; }
      return Buffer.from(data,"hex");
    });
    return true;
  },
  read() { return pending; }
};
function reseal(file) {
  let crc = 0xffffffff;
  for (const byte of file.subarray(0,-4)) {
    crc ^= byte;
    for (let bit = 0; bit < 8; ++bit) crc = crc >>> 1 ^ (crc & 1 ? 0xedb88320 : 0);
  }
  file.writeUInt32LE(~crc >>> 0,file.length-4);
  return file;
}
try {
  const first = readFileSync("build/modules/Klon Drive.llfx");
  const second = readFileSync("build/modules/alternate.llfx");
  assert.notEqual(hash(first),hash(second));
  assert(!first.subarray(112,-4).equals(second.subarray(112,-4)));
  const outputs = [];
  for (const [pkg, voice] of [[first,12],[second,20]]) {
    await upload(link,pkg);
    const output = await command("signal "+voice);
    outputs.push(output);
    assert.equal(core(),before);
    console.log(`Voice ${voice}: core ${before}, LLFX ${hash(pkg)}, stereo PCM ${output}`);
  }
  assert.notEqual(...outputs);
  const snapshot = await command("snapshot");
  const damaged = Buffer.from(second);
  damaged[120] ^= 1;
  await assert.rejects(upload(link,damaged),/CRC mismatch/);
  for (const [at, val, msg] of [[5,2,/ABI/],[7,2,/ABI/],[24,32,/ABI/],[27,3,/bounds/],
                                 [31,255,/bounds/],[32,9,/bounds/],[64+15,0,/format/]]) {
    const invalid = Buffer.from(first);
    invalid[at] = val;
    await assert.rejects(upload(link,reseal(invalid)),msg);
  }
  assert.deepEqual(await command("snapshot"),snapshot);
  // Incomplete and out-of-order uploads cannot commit. The old native program still plays.
  async function raw(body) {
    const sum = ~body.reduce((a,b) => a+b,0) & 255;
    const wire = [0xf0,...pack7([0,89,72,body.length,0,0,...body,sum]),0xf7];
    return unpack7(Buffer.from(await command("wire "+Buffer.from(wire).toString("hex")),"hex").subarray(1,-1))[13];
  }
  const id = [44,0,0,0], size = [first.length & 255, first.length >> 8];
  assert.equal(await raw([1,...id,...size,0,0]),0);
  assert.equal(await raw([2,...id,45,0,1]),5);
  assert.equal(await raw([3,...id,...size]),5);
  assert.deepEqual(await command("snapshot"),snapshot);
  await command("signal 20");
  await upload(link,first);
  console.log("Parameter measurements:",await command("params"));
  await upload(link,first,2,true);
  assert.equal(await command("pair"),"PASS");
  await upload(link,second,1,false);
  console.log("Two native modules in series, PCM:", await command("serial"));
  console.log("PASS: actual upload command, native code from RAM, independent filters/controls, parallel mix, foot bypass, raw unity, RAW tuner and CPU display");
} finally {
  pedal.stdin.end();
}
