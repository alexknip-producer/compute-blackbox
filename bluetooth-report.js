// SPDX-License-Identifier: GPL-3.0-only
const errors = ["OK", "Missing factory trims", "VM read failed", "VM187 CRC mismatch", "RF clock gate",
  "BBP timeout", "RF SPI timeout", "RF opcode", "DMA memory or guards", "PLL pointer", "BB BASE",
  "BB END", "BB enable", "Radio reset", "Audio transition", "Radio stalled", "Calibration timer"];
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
    "Fixed-divider VCO steps "+d.vcoSteps+" · found "+d.vcoFound+" · last band "+d.vcoBand,
    "Comparator [0x00011978] "+hex(d.comparator)
  ];
  if (d.vcoSteps && !d.vcoFound) lines.push("Warning · VCO fixed-divider search did not find an in-range band.");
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
  if (d.zeroEnd!==undefined) {
    if (d.zeroEnd) lines.push("Warning · experimental start allowed with zero BB END readback.");
    let adv="no start issued";
    if (d.advStarts) {
      adv=d.advEvents ? "event IRQ observed" : "start issued, no event IRQ observed";
      if (!d.mode || d.radioFault) adv+=" (radio stopped)";
    }
    lines.push("Advertising · "+adv+" · starts "+d.advStarts+" · event IRQs while advertising "+d.advEvents,
      "IRQ45 "+d.eventIrq+" · IRQ29 "+d.rxIrq+" · connection events "+d.connEvents,
      "Radio fault "+d.radioFault+" · "+(errors[d.radioFault] ?? "Unknown"));
    if (d.guardSamples) lines.push("Last DMA guard sample · head "+hex(d.liveHead)+" · middle "+hex(d.liveMiddle)+" · tail "+hex(d.liveTail));
    else lines.push("Runtime DMA guard sample unavailable.");
    const cal=["not run","valid","flat coarse response","invalid bank table or comparator","probe/time budget exhausted","timer stopped"];
    lines.push("Hardware VCO calibration · "+(cal[d.calibration] ?? "unknown")+" · "+d.calProbes+" probes · "+d.calUs+" µs",
      "Coarse top bank "+d.coarseBank+" · completed banks "+d.calRows);
    if (d.calRows) lines.push("Divider thresholds "+d.thresholds.join(" "));
    if (d.calibration===1) lines.push("Operating divider "+d.divider+" · measured bank "+d.calBank);
    lines.push("RF LUT · "+(["not completed","captured","calibrated"][d.lutSource] ?? "unknown")+" · calibrated bank fields "+d.lutWords+"/128");
    if (d.lutSource===1 && d.calibration!==1) lines.push("Warning · using captured channel banks.");
  }
  return lines.join("\n");
}
