// SPDX-License-Identifier: GPL-3.0-only
import {sha256hex} from "./pxpkg.js";

export const catalogURL="https://raw.githubusercontent.com/alexknip-producer/compute-blackbox/m3-development-48k/web/modules/catalog.json";
export async function moduleCatalog(url=catalogURL) {
  // GitHub raw caches branch URLs for five minutes even across page reloads.
  const request=new URL(url);
  request.searchParams.set("refresh",crypto.randomUUID());
  const response=await fetch(request,{cache:"no-store"});
  if (!response.ok) throw new Error("Could not read the GitHub LLFX catalog");
  const catalog=await response.json();
  if (catalog.format!==1 || !Array.isArray(catalog.modules)) throw new Error("Invalid LLFX catalog");
  return catalog.modules.map(m=>{
    if (!m.name || !m.category || !Number.isInteger(m.id) || !Number.isInteger(m.version) ||
        !/^[\w./-]+\.llfx$/i.test(m.file) || m.file.includes("..") || m.file.startsWith("/") ||
        !/^[a-f0-9]{64}$/.test(m.sha256)) throw new Error("Invalid module listing");
    const file=new URL(m.file,url);
    file.searchParams.set("sha256",m.sha256);
    return {...m,url:file.href};
  });
}

export function checkModule(b,wet=true,split=wet) {
  const v=new DataView(b.buffer,b.byteOffset,b.byteLength);
  if (b.length<68 || b.length>65534 || v.getUint32(0)!==0x4c4c4658 || v.getUint32(8,true)!==b.length)
    throw new Error("Invalid LLFX file");
  let crc=0xffffffff;
  for (const value of b.subarray(0,-4)) {
    crc^=value;
    for (let i=0;i<8;i++) crc=(crc>>>1)^((crc&1) ? 0xedb88320 : 0);
  }
  if ((~crc>>>0)!==v.getUint32(b.length-4,true)) throw new Error("LLFX CRC mismatch");
  if (b[4]!==1 || b[5]!==1 || ![1,2,3].includes(b[6]) || b[7]!==1 || v.getUint32(20,true)!==48000 ||
      v.getUint16(24,true)!==16 || b[33]!==1 || b[34]!==1 || (b[6]===3 ? (!split || b[35]!==2 || v.getUint16(36,true)!==0 || ![32,64,128].includes(b[60]) || b[61]<2 || b[61]>8 || v.getUint16(62,true)!==16) : b[35] && (!wet || b[35]!==1 || b[6]!==2 ||
      ![32,64,128].includes(b[60]) || b[61]!==2 || !v.getUint16(62,true)))) throw new Error("Incompatible LLFX audio profile");
  if ((!b[35] && v.getUint32(60,true)) || (b[6]===1 && v.getUint16(38,true))) throw new Error("Incompatible LLFX ABI");
  const code=v.getUint16(28,true), entry=v.getUint16(30,true);
  const state=v.getUint16(26,true)+65536*v.getUint16(38,true);
  let extra=0;
  if (b[6]===3) {
    const d=64+16*b[32];
    if (b[32]>8 || d+20>b.length || v.getUint32(d)!==0x53504c31) throw new Error("Invalid SPL1 descriptor");
    const tailState=v.getUint32(d+4,true), constants=v.getUint16(d+8,true), tail=v.getUint16(d+10,true);
    const selector=b[d+12], enable=b[d+13];
    if (!tailState || tailState>0x3e000 || ((constants|code)&3) || (tail&1) || tail>=code || tail===entry ||
        selector>=b[32] || enable>=b[32] || selector===enable || !b[d+14] || b[d+14]>8 || b[d+15]!==1)
      throw new Error("Invalid SPL1 bounds");
    const control=64+16*enable;
    if (v.getUint16(control+8,true)!==0 || v.getUint16(control+10,true)!==1 ||
        v.getUint16(control+12,true)!==0 || b[control+14]!==1 || v.getUint16(64+16*selector+10,true)>31)
      throw new Error("Invalid SPL1 controls");
    extra=16+constants;
  }
  if (b[32]>8 || state>0x3e000 || entry>=code || ((entry|code)&1) || 68+b[32]*16+extra+code!==b.length)
    throw new Error("Invalid LLFX bounds");
  function label(offset,length) {
    const field=b.subarray(offset,offset+length), end=field.indexOf(0);
    return end>0 && field.subarray(0,end).every(x=>x>=32 && x<=126);
  }
  if (!v.getUint32(12,true) || !v.getUint32(16,true) || !label(40,20)) throw new Error("Invalid LLFX identity");
  for (let i=0; i<b[32]; ++i) {
    const offset=64+16*i, wide=b[6]>=2;
    const [min,max,initial,step]=wide ?
      [v.getUint16(offset+8,true),v.getUint16(offset+10,true),v.getUint16(offset+12,true),b[offset+14]] :
      b.slice(offset+12,offset+16);
    if (!label(offset,wide ? 8 : 12) || (wide && b[offset+15]>1) || min>initial ||
        initial>max || !step || (max-min)%step || (initial-min)%step) throw new Error("Invalid LLFX control");
  }
  return {id:v.getUint32(12,true),version:v.getUint32(16,true)};
}
export async function downloadModule(entry) {
  const response=await fetch(entry.url,{cache:"no-store"});
  if (!response.ok) throw new Error("Module download failed");
  const b=new Uint8Array(await response.arrayBuffer());
  if (await sha256hex(b)!==entry.sha256) throw new Error("Module SHA-256 mismatch");
  const file=checkModule(b);
  if (file.id!==entry.id || file.version!==entry.version) throw new Error("Catalog and module disagree");
  return b;
}
