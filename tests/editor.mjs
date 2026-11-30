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
