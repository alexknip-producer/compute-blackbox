// SPDX-License-Identifier: GPL-3.0-only
// Connect the release browser code to the firmware's foreground/NOR model.
import assert from "node:assert/strict";
import {spawn} from "node:child_process";
import {readFile} from "node:fs/promises";
import {pack7,unpack7} from "../web/pxota.js";
import {basicFiles,replaceBasic,makeBackup,parseBackup,clear,prepareRestore,restore} from "../web/storage.js";
import {upload,restoreImpulse,microRequest,microList,editorState} from "../web/llfx.js";
import {loadBuild} from "../web/catalog.js";
import {packNamBank} from "../web/nam.js";

const root=new URL("../web/",import.meta.url);
const bytes=async path=>new Uint8Array(await readFile(new URL(path,root)));
globalThis.fetch=async path=>new Response(await bytes(path));
const build=await loadBuild("m8-storage-01");
await assert.rejects(basicFiles("m8-storage-01","bad"),/SHA-256/);
assert.equal((await basicFiles("m8-storage-01",build.basicDigest)).length,15);
const kit=await basicFiles("m8-micro-01",(await loadBuild("m8-micro-01")).basicDigest);
assert.equal(kit.length,18);
for (const name of ["DIGITAL DELAY","MUFF PRO","Tommy Overdrive"]) assert(kit.some(e=>e.name===name));
const model=spawn("build/host/wet",["--storage"],{stdio:["pipe","pipe","inherit"]});
const chunks=model.stdout[Symbol.asyncIterator]();
let pending=Buffer.alloc(0);
const operations=[];
const link={
  send(frame) {
    const body=unpack7(frame.slice(1,-1)).slice(6,-1);
    operations.push(body[0]);
    const size=Buffer.alloc(2);
    size.writeUInt16LE(body.length);
    model.stdin.write(Buffer.concat([size,Buffer.from(body)]));
    return true;
  },
  async read() {
    while (pending.length<2 || pending.length<2+pending.readUInt16LE()) {
      const {value,done}=await chunks.next();
      if (done) throw Error("NOR model stopped");
      pending=Buffer.concat([pending,value]);
    }
    const length=pending.readUInt16LE();
    const body=pending.subarray(2,2+length);
    pending=pending.subarray(2+length);
    return [240,...pack7([0,89,73,length,0,0,...body,~body.reduce((a,b)=>a+b,0)&255]),247];
  }
};
const status=()=>{};
const snapshot=async()=>parseBackup(await makeBackup(link,status));
const signature=b=>[b.active,b.prefs,...b.files.map(f=>[f.kind,f.id,f.sha256].join("/")).sort()];
try {
  const nam=packNamBank(await bytes("modules/pedal-effects-v1/NAM-DUAL.llfx"),
    [{name:"Test",weights:new Array(1871).fill(0)}]);
  const ir=await bytes("modules/pedal-effects-v1/ir/Atlanta.llir");
  await upload(link,nam,1,false,true);
  await restoreImpulse(link,ir);
  const kentaur=kit.find(m=>m.name==="KENTAUR");
  await upload(link,kentaur.bytes,1,false,true);
  const original=await snapshot();
  assert.equal(original.active,40);
  assert.equal(original.files.length,4);
  const envelope=JSON.parse(await (await makeBackup(link,status)).text());
  envelope.content.files[0].data="";
  await assert.rejects(parseBackup(new Blob([JSON.stringify(envelope)])),/damaged/);
  const broken=kit.map(e=>({...e}));
  broken.at(-1).bytes=broken.at(-1).bytes.slice();
  broken.at(-1).bytes[0]^=1;
  operations.length=0;
  await assert.rejects(replaceBasic(link,broken,status,"storage-model"));
  assert(!operations.includes(6));
  const oversized={...original,files:Array(80).fill(original.files.find(f=>f.kind==="fx"))};
  await assert.rejects(prepareRestore(link,oversized,status),/storage/);
  const invalid=original.files.find(f=>f.kind==="preset").bytes.slice();
  invalid[0]^=1;
  await assert.rejects(prepareRestore(link,{...original,files:[{kind:"preset",bytes:invalid}]},status));
  // Point a valid saved sequencer record at a drive with an incompatible schema.
  const presetFile=original.files.find(f=>f.kind==="preset");
  const incompatible=presetFile.bytes.slice(), view=new DataView(incompatible.buffer);
  view.setUint32(40+3*24,kentaur.id,true);
  let crc=0;
  for (const byte of incompatible.subarray(4,-4)) {
    crc^=byte<<8;
    for (let i=0;i<8;i++) crc=((crc<<1)^((crc&0x8000)?0x1021:0))&65535;
  }
  view.setUint32(incompatible.length-4,crc,true);
  await assert.rejects(prepareRestore(link,{...original,files:original.files.map(f=>
    f===presetFile ? {...f,bytes:incompatible} : f)},status),/ABI/);
  assert.deepEqual(signature(await snapshot()),signature(original));
  await replaceBasic(link,kit,status,"storage-model");
  const afterKit=await snapshot();
  assert.equal(afterKit.files.length,kit.length+3);
  for (const f of original.files) assert(afterKit.files.some(e=>e.sha256===f.sha256));
  await clear(link,status);
  const empty=await snapshot();
  assert.equal(empty.prefs,0xffffffff);
  assert.equal(empty.active,null);
  assert.deepEqual(empty.files.map(f=>f.id).sort(),kit.map(f=>f.id).sort());
  globalThis.fetch=()=>{throw Error("Offline restore performed network I/O");};
  await prepareRestore(link,original,status);
  // Disconnect after data was removed and one resource was written. Reuse
  // the same local archive after reconnect, independently of the release CDN.
  let writes=0;
  const interrupted={read:link.read,send(frame) {
    if (unpack7(frame.slice(1,-1))[6]===1 && ++writes===2) throw Error("Disconnected");
    return link.send(frame);
  }};
  await assert.rejects(restore(interrupted,original,status),/Disconnected/);
  await prepareRestore(link,original,status);
  await restore(link,original,status);
  assert.deepEqual(signature(await snapshot()),signature(original));
  // Legacy module without a factory bank: use the public editor protocol,
  // then remove every user record and restore the packed bank offline.
  await upload(link,kentaur.bytes,1,false);
  const revision=async()=>(await editorState(link)).rev;
  const action=async(op,id,data=[])=>microRequest(link,0,await revision(),op,id,data);
  const name=new Uint8Array(16);name.set(new TextEncoder().encode("Solo"));
  await action(3,0,name);
  assert.deepEqual(await microList(link,0,await revision()),[["Solo",128]]);
  await action(4,128);
  name[0]=77; await action(5,128,name);
  await action(2,128);
  const row=await action(1,128);
  await action(7,0,row);
  const withMicro=await snapshot();
  assert.equal(withMicro.files.filter(f=>f.kind==="micro").length,1);
  await action(6,129); await action(6,128);
  assert.deepEqual(await microList(link,0,await revision()),[]);
  await prepareRestore(link,withMicro,status);
  await restore(link,withMicro,status);
  assert.deepEqual(signature(await snapshot()),signature(withMicro));
  console.log("PASS storage NOR round trip, 18-module kit, IR/NAM, slot 40, missing LLFX, settings, offline restore and rejected preflights");
} finally {
  model.stdin.end();
}
