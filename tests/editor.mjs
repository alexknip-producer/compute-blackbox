// SPDX-License-Identifier: GPL-3.0-only
import assert from "node:assert/strict";
import {readdir,readFile} from "node:fs/promises";
import {moduleCatalog, downloadModule, checkModule, catalogURL} from "../web/module-library.js";

const root=new URL("../web/modules/",import.meta.url);
const source=new URL(".",catalogURL).href;
const lookedUp=new Set();
const current=JSON.parse(await readFile(new URL("catalog.json",root)));
globalThis.fetch=async url=>{
  const request=new URL(url);
  if (request.href===catalogURL) return Response.json({...current,modules:current.modules.slice(0,5)});
  if (request.pathname.endsWith("/catalog.json")) {
    assert(request.searchParams.has("refresh"));
    assert(!lookedUp.has(request.href),"Refresh reused a cached catalog URL");
    lookedUp.add(request.href);
    return Response.json(current);
  }
  return new Response(await readFile(new URL(request.pathname.slice(new URL(source).pathname.length),root)));
};
const rows=await moduleCatalog();
assert.equal(rows.length,current.modules.length);
assert.equal((await moduleCatalog()).length,current.modules.length);
assert.equal(lookedUp.size,2);
const packages=new Set(rows.map(row=>row.file));
const byVersion=new Map(rows.map(row=>[row.id+"@"+row.version,row]));
assert.equal(byVersion.size,rows.length,"Duplicate module ID and version");
for (const file of await readdir(new URL("pedal-effects-v1/",root))) {
  if (file.endsWith(".llfx")) assert(packages.has("pedal-effects-v1/"+file),file+" missing from catalog");
}
const sources=new URL("../modules/",import.meta.url);
for (const file of await readdir(sources,{recursive:true})) {
  if (!file.endsWith(".json")) continue;
  const spec=JSON.parse(await readFile(new URL(file,sources),"utf8"));
  if (!spec.id || !spec.parameters) continue;
  const id=Number(spec.id);
  const v2=byVersion.get(id+"@2");
  if (spec.version===1 && v2) {
    assert(!byVersion.has(id+"@1"),file+" v1 superseded by v2");
    continue;
  }
  assert.equal(byVersion.get(id+"@"+spec.version)?.name,spec.name,file+" missing from catalog");
}
for (const row of rows) {
  const bytes=await downloadModule(row);
  assert.deepEqual(checkModule(bytes),{id:row.id,version:row.version});
  if (bytes[35]) assert.throws(()=>checkModule(bytes,false),/profile/);
  bytes[40]^=1;
  assert.throws(()=>checkModule(bytes),/CRC/);
  await assert.rejects(downloadModule({...row,sha256:"0".repeat(64)}),/SHA-256/);
}
// Publishing another manifest entry is sufficient for discovery.
globalThis.fetch=async()=>Response.json({format:1,modules:[{...rows[0],name:"Published later",version:20}]});
assert.equal((await moduleCatalog())[0].name,"Published later");
console.log("PASS dynamic GitHub catalog, every published LLFX, CRC, SHA-256 and wet compatibility");

// Exercise paging over actual SysEx frames, including choice names on the last page.
const {editorSlot}=await import("../web/llfx.js");
const {pack7,unpack7}=await import("../web/pxota.js");
let image=await readFile(new URL(rows.find(row=>row.name==="RITMIK AMP").file,root));
assert.throws(()=>checkModule(image,true,true,false),/profile/);
let spec=JSON.parse(await readFile(new URL("pedal-effects/ritmik-amp/module.json",sources)));
const encode=new TextEncoder();
const pages=[];
let answer;
const link={
  send(frame) {
    const d=unpack7(frame.slice(1,-1)), field=d[17];
    assert.equal(d[11],3);
    let data;
    if (d[6]===36) {
      const part=spec.parameters.slice(field,field+4);
      data=new Uint8Array(21+22*part.length);
      data.set(image.slice(40,60)); data[20]=spec.parameters.length;
      const view=new DataView(data.buffer);
      part.forEach((p,k)=>{
        const at=21+22*k;
        data.set(encode.encode(p.name),at);
        [p.min,p.max,p.step,p.default].forEach((value,j)=>view.setUint16(at+12+2*j,value,true));
        data[at+21]=p.choices?.length || 0;
      });
    } else {
      assert.equal(d[6],39);
      const labels=spec.parameters[field].choices.slice(d[18],d[18]+8);
      data=new Uint8Array(12*labels.length);
      labels.forEach((label,i)=>data.set(encode.encode(label),12*i));
    }
    pages.push([d[6],field]);
    const body=[...d.slice(6,13),0,...data];
    answer=[0xf0,...pack7([0,0x59,0x49,body.length,0,0,...body,~body.reduce((s,v)=>s+v,0)&255]),0xf7];
    return true;
  },
  async read() { return answer; }
};
const slot=await editorSlot(link,3,17);
assert.deepEqual(pages,[[36,0],[39,0],[36,4],[36,8],[39,8]]);
assert.deepEqual(slot.params.map(p=>p.name),spec.parameters.map(p=>p.name));
assert.deepEqual(slot.params[0].choices,["CLEAN","BREAKUP","CRUNCH","LEAD"]);
assert.deepEqual(slot.params[8].choices,["OFF","ON"]);
console.log("PASS named Web MIDI channel and Stomp controls across three pages");

for (const slug of ["graphic-10","studio-eq"]) {
  spec=JSON.parse(await readFile(new URL("pedal-effects/eq/"+slug+".json",sources)));
  image=await readFile(new URL(rows.find(row=>row.id===Number(spec.id)).file,root));
  const eq=await editorSlot(link,3,17);
  assert.equal(eq.category,"EQ");
  assert.deepEqual(eq.params.map(p=>[p.name,p.value,p.choices]),spec.parameters.map(p=>[p.name,p.default,p.choices]));
  assert.equal(eq.params.at(-1).name,"VOLUME");
  assert.equal(eq.params.at(-1).choices[24],"+12 dB");
}
console.log("PASS Graphic 10 and Studio EQ Web MIDI control pages, Q and signed gain labels");
