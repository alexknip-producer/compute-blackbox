// SPDX-License-Identifier: GPL-3.0-only
import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { checkModule } from "../web/module-library.js";

const bytes=await readFile(new URL("../web/modules/pedal-effects-v1/quadramaschine.llfx",import.meta.url));
assert.equal(checkModule(bytes).version,10);
assert.throws(()=>checkModule(bytes,...Array(23).fill(true),false),/shared LLFX tables/i);
const offset=i=>68+24*i+22;
const first=bytes.readUInt16LE(offset(6));
assert.equal(bytes.readUInt16LE(offset(14)),first);
for (const bad of [first+1,bytes.readUInt16LE(offset(0)),65535]) {
  const damaged=Buffer.from(bytes);
  damaged.writeUInt16LE(bad,offset(14));
  let crc=0xffffffff;
  for (const byte of damaged.subarray(0,-4)) {
    crc^=byte;
    for (let bit=0;bit<8;++bit) crc=(crc>>>1)^((crc&1) ? 0xedb88320 : 0);
  }
  damaged.writeUInt32LE(~crc>>>0,damaged.length-4);
  assert.throws(()=>checkModule(damaged),/choice table reference/);
}
console.log("PASS shared LLFX tables, device capability and malformed aliases");
