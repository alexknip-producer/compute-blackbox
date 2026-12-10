// SPDX-License-Identifier: GPL-3.0-only
import assert from "node:assert/strict";
import {crc32} from "node:zlib";
import {readFile} from "node:fs/promises";
import {pack7, unpack7} from "../web/pxota.js";
import {uploadImpulse,removeImpulse,effectCapabilities} from "../web/llfx.js";

const file = await readFile("build/modules/cab/Atlanta.llir");
function pedal(flags) {
  let reply, token;
  const ops = [], received = [];
  return {
    ops, received,
    send(frame) {
      const body = unpack7(frame.slice(1,-1)).slice(6,-1);
      const [op,...rest] = body;
      const id = rest.slice(0,4), offset = body[5]+256*body[6];
      ops.push(op);
      if (op === 1) { token=id; assert.deepEqual(body.slice(7),[0,0]); }
      if (op === 1 || op === 11) assert.equal(offset,file.length);
      if (op === 2 || op === 11) assert.deepEqual(id,token);
      if (op === 14) assert.deepEqual(body.slice(5),[0,0,31,0,0,0,0x78,0x56,0x34,0x12]);
      if (op === 2) {
        assert.equal(offset,received.length);
        assert.ok(body.length-7 <= 256);
        received.push(...body.slice(7));
      }
      const ack = [...body.slice(0,7),0,...(op === 9 ? [16,flags] : [])];
      const sum = ack.reduce((a,b) => a+b,0);
      reply = [0xf0,...pack7([0,0x59,0x49,ack.length,0,0,...ack,~sum & 255]),0xf7];
      return true;
    },
    async read() { return reply; }
  };
}
const compatible = pedal(3);
await uploadImpulse(compatible,file);
assert.deepEqual(compatible.ops.slice(0,2),[9,1]);
assert.equal(compatible.ops.at(-1),11);
assert.deepEqual(Buffer.from(compatible.received),file);
const original = Buffer.from(file);
for (let slot=0;slot<8;++slot) {
  const device=pedal(3);
  await uploadImpulse(device,file,{destinationSlot:slot});
  const moved=Buffer.from(device.received);
  assert.equal(moved.readUInt16LE(6),slot);
  assert.deepEqual(moved.subarray(8,-4),original.subarray(8,-4));
  assert.equal(moved.readUInt32LE(moved.length-4),crc32(moved.subarray(0,-4)));
}
assert.deepEqual(file,original);
await assert.rejects(uploadImpulse(pedal(3),file,{destinationSlot:8}),/slots 0–7/);
const damaged=Buffer.from(file);
damaged[20]^=1;
const untouched=pedal(3);
await assert.rejects(uploadImpulse(untouched,damaged,{destinationSlot:7}),/CRC mismatch/);
assert.deepEqual(untouched.ops,[]);
const custom = Buffer.from(file);
for (const slot of [7,8]) {
  custom.writeUInt16LE(slot,6);
  custom.writeUInt32LE(crc32(custom.subarray(0,-4)),custom.length-4);
  const device = pedal(3);
  if (slot === 7) {
    await uploadImpulse(device,custom);
    assert.deepEqual(Buffer.from(device.received),custom);
  } else {
    await assert.rejects(uploadImpulse(device,custom), /CAB IR supports slots 0–7/);
    assert.deepEqual(device.ops,[]);
  }
}
const old = pedal(1);
await assert.rejects(uploadImpulse(old,file), /ABI 1.3/);
assert.deepEqual(old.ops,[9]);
await assert.rejects(uploadImpulse(old,file.subarray(0,-4)), /Invalid LIR1/);

assert.equal((await effectCapabilities(compatible)).irRemove,false);
const current=pedal(31);
assert.equal((await effectCapabilities(current)).irRemove,true);
await removeImpulse(current,{id:31,generation:0x12345678});
assert.deepEqual(current.ops,[9,14]);
console.log("PASS LIR1 capability flags, relocation to all 8 slots, CRC validation and generation-checked removal");
