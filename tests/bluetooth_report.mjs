// SPDX-License-Identifier: GPL-3.0-only
import assert from "node:assert/strict";
import {bluetoothDiagnostic} from "../web/llfx.js";
import {formatBluetoothReport} from "../web/bluetooth-report.js";
import {pack7, unpack7} from "../web/pxota.js";

const device={id:{text:"BlackBox_972"},name:"Black Box USB"};
const baseline=[0,11,19,15,3454,0xbbd001,0xbd000,15,0x1c045e8,0,6,0,58,0x20081];
const extra=[3,0x1c045e8,0x1c04004,0x1c045e8,0,0x1c045e8,0x1c04004,0,0x94bde712,0x6b4218ed,
  0x3b372f1f,0x3a39,0x0901,0x20081,0x20081,0x20081,0x40081,0x20081,0x20081,0];

function linkFor(answer) {
  let reply;
  return {
    send(frame) {
      const header=unpack7(frame.slice(1,-1)).slice(6,13);
      assert.equal(header[0],58);
      const {status=0,words=[]}=answer(header[5]);
      const body=[...header,status];
      for (const word of words) for (let shift=0;shift<32;shift+=8) body.push((word>>>shift)&255);
      reply=[0xf0,...pack7([0,0x59,0x49,body.length,0,0,...body,~body.reduce((a,b)=>a+b,0)&255]),0xf7];
      return true;
    },
    async read() { return reply; }
  };
}
const modern=await bluetoothDiagnostic(linkFor(page=>{
  assert.equal(page,1);
  return {words:[...baseline,...extra]};
}));
const report=formatBluetoothReport(modern,device);
for (const value of ["E11 · BB END","0x00BBD001","0x0002FCBC","0x01C045E8","Probe 6 · band 58 · 0x00020081 (low)",
                      "Warning · VCO","DMA guard head 0x94BDE712","0x00000000"]) assert.ok(report.includes(value),value);
const pages=[];
const experimental=await bluetoothDiagnostic(linkFor(page=>{
  pages.push(page);
  if (page===1) return {words:[...baseline,7,...extra.slice(1)]};
  return {words:[1,1,7,9,2,2,3,0x94bde712,0x94bde712,0x6b4218ed,0,1,147,63,47,121,33,128,12000,2,...Array(12).fill(0x65646362)]};
}));
assert.deepEqual(pages,[1,2]);
const run=formatBluetoothReport(experimental,device);
for (const value of ["experimental start","event IRQ observed","IRQ45 9 · IRQ29 2","middle 0x94BDE712","calibrated bank fields 128/128","Divider thresholds 98 99 100 101"]) assert.ok(run.includes(value),value);
assert.match(formatBluetoothReport({...experimental,lutSource:1,calibration:2,advEvents:0},device),/using captured channel banks/);
const requests=[];
const legacy=await bluetoothDiagnostic(linkFor(page=>{
  requests.push(page);
  return page ? {status:5} : {words:baseline};
}));
assert.deepEqual(requests,[1,0]);
assert.match(formatBluetoothReport(legacy,device),/Legacy report/);
await assert.rejects(bluetoothDiagnostic(linkFor(()=>({status:5}))),/does not provide/);
await assert.rejects(bluetoothDiagnostic(linkFor(()=>({words:baseline}))),/length/);
const empty=formatBluetoothReport({...modern,samples:0,vcoSteps:0},device);
assert.match(empty,/samples unavailable/);
assert.doesNotMatch(empty,/Warning|DMA guard head/);
console.log("PASS Bluetooth SysEx report, raw comparator probes, legacy firmware and incomplete snapshots");
