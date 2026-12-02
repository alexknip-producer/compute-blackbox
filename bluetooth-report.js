// SPDX-License-Identifier: GPL-3.0-only
const errors = ["OK", "Missing factory trims", "VM read failed", "VM187 CRC mismatch", "RF clock gate",
  "BBP timeout", "RF SPI timeout", "RF opcode", "DMA memory or guards", "PLL pointer", "BB BASE",
  "BB END", "BB enable", "Radio reset", "Audio transition"];
const hex = n => "0x"+n.toString(16).toUpperCase().padStart(8,"0");

export function formatBluetoothReport(d, device) {
  const mode=["OFF","Peripheral","Central"][d.mode] ?? "Unknown";
  const lines=[
    "COMPUTE Bluetooth diagnostic", device.id.text+" · "+device.name,
    "Mode "+d.mode+" ("+mode+")",
    "Error E"+String(d.error).padStart(2,"0")+" · "+(errors[d.error] ?? "Unknown"),
    "Stage "+d.stage+" · RF group "+d.rfGroup+" · operation "+d.operation,
    "Last RF operation address/code "+hex(d.address),
    "Factory VM "+hex(d.vmBase)+" · trim mask "+hex(d.trimMask),
    "Failure expected "+hex(d.expected)+" · observed "+hex(d.observed),
    "VCO steps "+d.vcoSteps+" · found "+d.vcoFound+" · last band "+d.vcoBand,
    "Comparator [0x00011978] "+hex(d.comparator)
  ];
  if (d.vcoSteps && !d.vcoFound) lines.push("Warning · VCO search did not find an in-range band.");
  if (d.samples === undefined) {
    lines.push("Legacy report · individual probes and baseband samples unavailable.");
  } else {
    for (let i=0;i<Math.min(d.vcoSteps,7);++i) {
      const band=((i<4 ? d.bands0 : d.bands1) >>> (8*(i%4))) & 255;
      const result=d["probe"+i];
      const flags=["in range","low","high","low and high"][(result>>>17)&3];
      lines.push("Probe "+(i+1)+" · band "+band+" · "+hex(result)+" ("+flags+")");
    }
    if (d.samples&1) {
      lines.push("BB END [0x0002FCBC] target "+hex(d.endTarget)+" · after write "+hex(d.endWritten));
      if (d.endWritten!==d.endTarget) lines.push("Warning · immediate BB END readback differs from target.");
    } else lines.push("Immediate BB END sample unavailable.");
    if (d.samples&2) {
      lines.push("Before link start (target / readback)",
        "T34 [0x00028034] "+hex(d.t34Final),
        "PLL [0x0002FC88] "+hex(d.pllTarget)+" / "+hex(d.pllFinal),
        "BB BASE [0x0002FC84] "+hex(d.baseTarget)+" / "+hex(d.baseFinal),
        "BB END [0x0002FCBC] "+hex(d.endTarget)+" / "+hex(d.endFinal),
        "DMA guard head "+hex(d.guardHead)+" · tail "+hex(d.guardTail));
    } else lines.push("Pre-start register and guard samples unavailable.");
  }
  return lines.join("\n");
}
