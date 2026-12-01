// SPDX-License-Identifier: GPL-3.0-only
import assert from "node:assert/strict";
import {spawnSync} from "node:child_process";
import {encodeCab} from "../web/cab-wav.js";

for(const n of [1,32,33,512,513,8192]) {
  const taps=Array.from({length:n},(_,i)=>Math.sin(1+i)*Math.exp(-i/80)/10);
  const reference=spawnSync("python3",["-c",
    "import json,sys; from sdk.llfx.ir import encode,cabinet_taps; sys.stdout.buffer.write(encode(cabinet_taps(json.load(sys.stdin)),3,'Cabinet'))"],
    {input:JSON.stringify(taps)});
  assert.equal(reference.status,0);
  assert.deepEqual(Buffer.from(encodeCab(taps,3,"Cabinet")),reference.stdout);
}
console.log("PASS browser LIR1 matches SDK at Short/Long partition boundaries");
