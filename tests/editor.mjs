// SPDX-License-Identifier: GPL-3.0-only
import assert from "node:assert/strict";
import {readFile} from "node:fs/promises";
import {moduleCatalog, downloadModule, checkModule, catalogURL} from "../web/module-library.js";

const root=new URL("../web/modules/",import.meta.url);
const source=new URL(".",catalogURL).href;
globalThis.fetch=async url=>new Response(await readFile(new URL(String(url).slice(source.length),root)));
const rows=await moduleCatalog();
assert(rows.length>0);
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
