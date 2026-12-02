// SPDX-License-Identifier: GPL-3.0-only
// Solicited LLFX multirate status over the existing musical SysEx transport.
// A response identifies visible parameter indices, independent of their names.
let sequence=0;
export async function delayReadouts(link,id) {
  const request=[0xf0,0x7d,76,68,1,sequence=(sequence+1)&127];
  for (let n=id>>>0,k=0;k<5;++k,n>>>=7) request.push(n&127);
  link.drain();
  if (!link.send([...request,0xf7])) return null;
  const deadline=performance.now()+90;
  while (performance.now()<deadline) {
    const msg=await link.read(Math.max(1,deadline-performance.now()));
    if (!msg) break;
    if (msg.length<14 || msg.length>32 || msg.length%2 || msg.at(-1)!==0xf7 ||
        !request.every((v,k)=>msg[k]===(k===4 ? 2 : v))) continue;
    const values=new Map();
    for (let k=11;k<msg.length-1;k+=2) {
      const field=msg[k], code=msg[k+1], rate=code&63;
      if (field>127 || code>127 || ![12,24,48].includes(rate) || values.has(field)) return null;
      values.set(field,rate+"k"+(code&64 ? " · LIMIT" : ""));
    }
    return values;
  }
  return null;
}
