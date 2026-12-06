// SPDX-License-Identifier: GPL-3.0-only
// parameter and service references are one-based in the LMD1 wire format.
export function decodeModuleUI(bytes,count) {
  const extended=!!(bytes[0]&128), groups=bytes[0]&127, rules=bytes[1];
  const first=extended ? 9 : 6, n=extended ? bytes[7] : 16, header=first+n;
  if (groups>32 || n<2 || n>32 || bytes.length!==header+2*count+17*groups+8*rules)
    throw Error("Invalid LLFX UI size");
  const roles=Array.from(bytes.slice(2,extended ? 7 : 6));
  const refs=Array.from(bytes.slice(first,header));
  const present=extended || !!roles[0];
  const used=roles.filter(Boolean).concat(refs);
  if (used.some(r=>r>count) || (!roles[0] && roles.slice(1,4).some(Boolean)) ||
      (present ? refs.includes(0) || new Set(refs).size!==n : refs.some(Boolean)) ||
      (extended && (new Set(used).size!==used.length || bytes[8]>1 || (roles[0] && n!==16))))
    throw Error("Invalid LLFX sequence bindings");
  const sequence=present ? {pattern:roles[0]-1,length:(roles[4]||0)-1,
    steps:refs.map(r=>r-1)} : null;
  const fields=[];
  for (let i=0;i<count;++i) {
    const group=bytes[header+2*i], widget=bytes[header+1+2*i];
    if (group>groups || widget>3) throw Error("Invalid LLFX widget");
    fields.push({group,widget});
  }
  const sections=[];
  let at=header+2*count;
  for (let i=0;i<groups;++i,at+=17) {
    const label=bytes.slice(at+1,at+17), end=label.indexOf(0);
    if (bytes[at]>2 || end<1 || label.slice(0,end).some(c=>c<32 || c>126))
      throw Error("Invalid LLFX section");
    sections.push({kind:bytes[at],title:new TextDecoder().decode(label.slice(0,end))});
  }
  return {sequence,fields,sections};
}
