// SPDX-License-Identifier: GPL-3.0-only
// parameter and service references are one-based in the LMD1 wire format.
export function decodeModuleUI(bytes,count) {
  const groups=bytes[0], rules=bytes[1];
  if (groups>32 || bytes.length!==22+2*count+17*groups+8*rules)
    throw Error("Invalid LLFX UI size");
  const sequence=bytes[2] ? {pattern:bytes[2]-1,steps:Array.from(bytes.slice(6,22),n=>n-1)} : null;
  if (bytes.slice(2,22).some(ref=>ref>count) || (sequence ?
      sequence.steps.includes(-1) || new Set(sequence.steps).size!==16 : bytes.slice(3,22).some(Boolean)))
    throw Error("Invalid LLFX sequence bindings");
  const fields=[];
  for (let i=0;i<count;++i) {
    const group=bytes[22+2*i], widget=bytes[23+2*i];
    if (group>groups || widget>3) throw Error("Invalid LLFX widget");
    fields.push({group,widget});
  }
  const sections=[];
  let at=22+2*count;
  for (let i=0;i<groups;++i,at+=17) {
    const label=bytes.slice(at+1,at+17), end=label.indexOf(0);
    if (bytes[at]>2 || end<1 || label.slice(0,end).some(c=>c<32 || c>126))
      throw Error("Invalid LLFX section");
    sections.push({kind:bytes[at],title:new TextDecoder().decode(label.slice(0,end))});
  }
  return {sequence,fields,sections};
}
