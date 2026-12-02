// SPDX-License-Identifier: GPL-3.0-only
import assert from "node:assert/strict";
import {delayReadouts} from "../web/delay-readouts.js";

const id=0x51554144;
function transport(response) {
  let queue=[];
  return {
    drain() { queue=[]; },
    send(message) {
      assert.deepEqual(message.slice(6),[68,2,85,10,5,247]);
      queue=response(message.slice(0,-1).map((v,i)=>i===4 ? 2 : v));
      return true;
    },
    async read() { return queue.shift(); }
  };
}
const link=transport(header=>{
  const wrong=header.slice();
  wrong[5]^=1;
  return [[...wrong,8,48,247],[...header,17,48,25,24,33,12,41,24,9,76,247]];
});
assert.deepEqual([...await delayReadouts(link,id)],
  [[17,"48k"],[25,"24k"],[33,"12k"],[41,"24k"],[9,"12k · LIMIT"]]);
for (const fields of [[9,11],[9,48,9,24],[9],[9,48,2]])
  assert.equal(await delayReadouts(transport(h=>[[...h,...fields,247]]),id),null);
console.log("PASS live delay readouts, LIMIT, transaction matching and invalid replies");
