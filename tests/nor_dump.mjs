// SPDX-License-Identifier: GPL-3.0-only
import assert from "node:assert/strict";
import {createHash,webcrypto} from "node:crypto";
import {spawn} from "node:child_process";
import {once} from "node:events";
import {dumpNor} from "../web/llfx.js";
import {pack7,unpack7} from "../web/pxota.js";
globalThis.crypto ??= webcrypto;

async function run(scenario) {
  const child=spawn(process.argv[2],[scenario],{stdio:["pipe","pipe","inherit"]});
  const exit=once(child,"exit"), output=child.stdout[Symbol.asyncIterator]();
  let pending=Buffer.alloc(0), last, dropped=false, closed=false;
  const link={
    send(frame) {
      const request=unpack7(frame.slice(1,-1));
      assert.equal(request[2],0x48);
      assert.equal(request[6],61);
      last=request[11]+256*request[12];
      closed ||= last===65534;
      if ((scenario==="disconnect" || scenario==="timeout") && last===2) {
        child.stdin.end();
        this.lost=true;
        return false;
      }
      return child.stdin.write(Buffer.from(request.slice(6,13)));
    },
    async read() {
      while (!pending.length || pending.length<1+pending[0]) {
        const {value,done}=await output.next();
        assert.ok(!done,"Unexpected end of firmware replies");
        pending=Buffer.concat([pending,value]);
      }
      const n=pending[0], body=pending.subarray(1,n+1);
      pending=pending.subarray(n+1);
      if (scenario==="success" && last===777 && !dropped) {dropped=true; return null;}
      const sum=body.reduce((a,b)=>a+b,0);
      return [0xf0,...pack7([0,0x59,0x49,n,0,0,...body,~sum&255]),0xf7];
    }
  };
  const progress=[];
  try {
    const result=dumpNor(link,(id,size,pass,done)=>{
      assert.equal(id,0x856014);
      assert.equal(size,0x100000);
      progress.push(pass*size+done);
    });
    if (scenario==="success") {
      const {bytes,sha256}=await result;
      const expected=Uint8Array.from({length:1<<20},(_,i)=>(i*73)^(i>>8)^(i>>16));
      assert.deepEqual(bytes,expected);
      assert.equal(sha256,createHash("sha256").update(expected).digest("hex"));
      assert.equal(progress.at(-1),2*expected.length);
      assert.ok(progress.every((n,i)=>!i || n>=progress[i-1]));
      assert.ok(closed && dropped);
    } else if (scenario==="mismatch") {
      await assert.rejects(result,/verification failed/);
      assert.ok(closed);
    } else await assert.rejects(result,/MIDI send failed/);
  } finally { child.stdin.end(); }
  assert.deepEqual(await exit,[0,null]);
}
for (const scenario of ["success","mismatch","disconnect","timeout"]) await run(scenario);
await assert.rejects(dumpNor({exchange(){}},()=>{}),/requires USB/);
console.log("PASS two physical reads of every byte, SHA-256, retry, mismatch, disconnect, inactivity and USB-only access");
