// SPDX-License-Identifier: GPL-3.0-only
import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { moduleCatalog, downloadModule, checkModule, catalogURL } from "../web/module-library.js";

const root=new URL("../web/modules/",import.meta.url);
const manifest=JSON.parse(await readFile(new URL("catalog.json",root)));
const row=manifest.modules.find(m=>m.name==="POLY24");
const bytes=new Uint8Array(await readFile(new URL(row.file,root)));
assert.deepEqual(checkModule(bytes),{id:row.id,version:row.version});
const bad={...row,sha256:"0".repeat(64),url:new URL(row.file,catalogURL).href};
const requests=new Set();
let payload=bytes;
globalThis.fetch=async (url,options)=>{
  const request=new URL(url);
  assert.equal(options.cache,"no-store");
  assert(request.searchParams.has("refresh"));
  assert(!requests.has(request.href),"Retry reused cached URL");
  requests.add(request.href);
  return new Response(payload);
};
await assert.rejects(downloadModule(bad),/SHA-256 mismatch/);
assert.deepEqual(await downloadModule(bad,{reinstall:true}),bytes);
await assert.rejects(downloadModule(bad),/SHA-256 mismatch/);
assert.deepEqual(await downloadModule({...bad,sha256:row.sha256}),bytes);
await assert.rejects(downloadModule({...bad,id:row.id+1},{reinstall:true}),/Catalog and module disagree/);
await assert.rejects(downloadModule({...bad,version:row.version+1},{reinstall:true}),/Catalog and module disagree/);
payload=bytes.slice();payload[40]^=1;
await assert.rejects(downloadModule(bad,{reinstall:true}),/CRC mismatch/);
payload=bytes;
assert.deepEqual(await downloadModule({...bad,sha256:row.sha256}),bytes);
console.log("PASS Reinstall ignores catalog SHA only; Install/Update remain strict, CRC and identity required, retries use fresh URLs.");
